/*
   Copyright (C) 2000, 2001  Ryan Nunn

   This program is free software; you can redistribute it and/or
   modify it under the terms of the GNU General Public License
   as published by the Free Software Foundation; either version 2
   of the License, or (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program; if not, write to the Free Software
   Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
   */

// XMIDI/MIDI Converter/Loader


#include "eastwood/XmiFile.h"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>
#include <limits>
#include <sstream>

// XMIDI Controllers
#define XMIDI_CONTROLLER_FOR_LOOP	116
#define XMIDI_CONTROLLER_NEXT_BREAK	117

// Maximum number of for loops we'll allow
#define XMIDI_MAX_FOR_LOOP_COUNT	128

// This is used to correct incorrect patch, vol and pan changes in midi files
// The bias is just a value to used to work out if a vol and pan belong with a 
// patch change. This is to ensure that the default state of a midi file is with
// the tracks centred, unless the first patch change says otherwise.
#define PATCH_VOL_PAN_BIAS	5

namespace eastwood {

namespace {

constexpr std::size_t midiHeaderBytes = 22; // 14 for MThd, 8 for MTrk.

std::array<char, midiHeaderBytes> makeMidiHeader(uint16_t division, uint32_t trackBytes)
{
    std::array<char, midiHeaderBytes> header{
        'M', 'T', 'h', 'd', 0, 0, 0, 6, // MThd and its payload length.
        0, 0, 0, 1, 0, 0,             // Format 0, one track, division.
        'M', 'T', 'r', 'k', 0, 0, 0, 0, // MTrk and its payload length.
    };
    header[12] = static_cast<char>(division >> 8);
    header[13] = static_cast<char>(division & 0xff);
    for (unsigned pos = 0; pos < 4; ++pos)
        header[18 + pos] = static_cast<char>((trackBytes >> (24 - pos * 8)) & 0xff);
    return header;
}

} // namespace

struct midi_event
{
    int32_t			time;
    EventType			status;

    uint8_t			data[2];

    std::vector<uint8_t>	buffer;

    midi_event			*next;

    midi_event() : time(0), status(), buffer(), next(nullptr)
    {
    }

};

namespace {

void freeEvents(midi_event* event) noexcept
{
    while (event) {
        auto* next = event->next;
        delete event;
        event = next;
    }
}

struct EventOwner {
    EventOwner(const std::vector<midi_event*>& tracks, midi_event* pending)
        : tracks(tracks), pending(pending) {}

    ~EventOwner()
    {
        freeEvents(pending);
        for (auto* track : tracks)
            freeEvents(track);
    }

    EventOwner(const EventOwner&) = delete;
    EventOwner& operator=(const EventOwner&) = delete;

    const std::vector<midi_event*> tracks;
    midi_event* const pending;
};

}

// Constructor
XmiFile::XmiFile(std::istream &source) :
    info(), _iff(source), _events(), timing(), list(nullptr), current(nullptr)
{
    try {
        extractTracks();
        auto events = std::make_shared<EventOwner>(_events, list);
        // Parsing is complete. Reuse the IFF current-chunk control block
        // slot for the events, without pretending there is a current chunk.
        // Even code compiled against the old header copies this shared_ptr
        // along with the raw track pointers, so existing copies stay valid.
        _iff._chunk = IffChunk(std::move(events), nullptr);
    } catch (...) {
        clearEvents();
        throw;
    }
}

XmiFile::~XmiFile() = default;

std::vector<std::string> XmiFile::decodeMidi(std::istream& source)
{
    XmiFile file(source);
    std::vector<std::string> tracks;
    tracks.reserve(static_cast<std::size_t>(file.number_of_tracks()));
    for (int32_t index = 0; index < file.number_of_tracks(); ++index) {
        std::ostringstream output(std::ios::binary);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        if (file.retrieve(static_cast<uint32_t>(index), output) < 0)
            throw std::ios_base::failure("Could not write MIDI track");
        tracks.push_back(std::move(output).str());
    }
    return tracks;
}

void XmiFile::clearEvents() noexcept
{
    // Constructor failure before the shared owner takes over.
    freeEvents(list);
    for (auto* track : _events)
        freeEvents(track);
}

int32_t XmiFile::retrieve(uint32_t track, std::ostream &dest)
{
    if (_events.empty())
        throw(Exception(LOG_ERROR, __FUNCTION__, "No midi data in loaded."));

    if (track >= info.tracks)
        throw(Exception(LOG_ERROR, __FUNCTION__, "Can't retrieve MIDI data, track out of range"));

    if (!dest)
        return -1;

    // Stage only the track payload so the caller's stream need not be seekable.
    std::ostringstream payload(std::ios::binary);
    payload.exceptions(std::ios::badbit | std::ios::failbit);
    writeTrackEvents(payload, _events[track]);
    const auto bytes = payload.view();
    if (bytes.size() > std::numeric_limits<int32_t>::max() - midiHeaderBytes)
        throw(Exception(LOG_ERROR, __FUNCTION__, "MIDI track is too large"));

    const auto header = makeMidiHeader(static_cast<uint16_t>(timing[track]),
                                       static_cast<uint32_t>(bytes.size()));
    dest.write(header.data(), header.size());
    dest.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return dest ? static_cast<int32_t>(header.size() + bytes.size()) : -1;
}

// Sets current to the new event and updates list
void XmiFile::createNewEvent(int32_t time)
{
    if (!list) {
	list = current = new midi_event;
	if (time)
	    current->time = time;
	return;
    }

    if (time < 0) {
	midi_event *event = new midi_event;
	event->next = list;
	list = current = event;
	return;
    }

    if (current->time > time)
	current = list;

    while (current->next) {
	if (current->next->time > time)	{
	    midi_event *event = new midi_event;

	    event->next = current->next;
	    current->next = event;
	    current = event;
	    current->time = time;
	    return;
	}

	current = current->next;
    }

    current->next = new midi_event;
    current = current->next;
    current->time = time;
}


namespace {

uint8_t readXmiByte(std::istream& chunk)
{
    const int byte = chunk.get();
    if (byte == std::istream::traits_type::eof())
        throw Exception(LOG_ERROR, "XmiFile", "Incomplete XMIDI event");
    return static_cast<uint8_t>(byte);
}

int32_t addXmiTicks(int32_t time, uint32_t ticks)
{
    constexpr unsigned scale = 3;
    if (ticks > static_cast<uint32_t>(std::numeric_limits<int32_t>::max() - time) / scale)
        throw Exception(LOG_ERROR, "XmiFile", "XMIDI event time is too large");
    return time + static_cast<int32_t>(ticks * scale);
}

// Conventional 7-bit MIDI variable-length value (payload size or duration).
uint32_t readMidiVlq(std::istream &chunk)
{
    uint32_t value = 0;
    for (unsigned group = 0; group < 4; ++group) {
        const auto byte = readXmiByte(chunk);
        value = (value << 7) | (byte & 0x7f);
        if (!(byte & 0x80))
            return value;
    }
    throw Exception(LOG_ERROR, "XmiFile", "XMIDI variable-length value is too large");
}

// XMI delays add up to four low-bit bytes. Leave the next status byte
// in the stream; it belongs to the event decoder, not to the delay.
uint32_t readXmiDelta(std::istream &chunk)
{
    uint32_t delta = 0;
    for (unsigned count = 0; count < 4; ++count) {
        const auto next = chunk.peek();
        if (next == std::istream::traits_type::eof() || (next & 0x80))
            break;
        delta += readXmiByte(chunk);
    }
    return delta;
}

char* appendMidiVlq(char* destination, uint32_t value)
{
    // A MIDI VLQ is at most four 7-bit groups.
    if (value > 0x0fffffff)
        throw Exception(LOG_ERROR, "putVLQ", "MIDI variable-length value is too large");

    std::array<char, 4> bytes;
    auto* first = bytes.data() + bytes.size();
    *--first = static_cast<char>(value & 0x7f);
    while ((value >>= 7) != 0)
        *--first = static_cast<char>((value & 0x7f) | 0x80);
    return std::copy(first, bytes.data() + bytes.size(), destination);
}

} // namespace

void XmiFile::putVLQ(std::ostream &dest, uint32_t value)
{
    std::array<char, 4> bytes;
    const auto* end = appendMidiVlq(bytes.data(), value);
    dest.write(bytes.data(), end - bytes.data());
}

// Size 1 and 2 are ordinary event payloads; size 3 adds XMI duration.
void XmiFile::convertEvent(std::istream &chunk, int32_t time, EventType status, int32_t size)
{
    const auto first = readXmiByte(chunk);
    const auto second = size > 1 ? readXmiByte(chunk) : uint8_t{0};
    const auto noteEnd = size == 3 ? addXmiTicks(time, readMidiVlq(chunk)) : time;

    createNewEvent(time);
    current->status = status;
    current->data[0] = first;
    if (size > 1)
        current->data[1] = second;
    if (size != 3)
        return;

    // XMI stores the duration on the note-on; MIDI needs a later note-off.
    auto* noteOn = current;
    createNewEvent(noteEnd);
    current->status = status;
    current->data[0] = first;
    current->data[1] = 0;
    current = noteOn;
}

void XmiFile::convertSystemMessage(std::istream &chunk, int32_t time, EventType status)
{
    const auto type = status == EV_META ? readXmiByte(chunk) : uint8_t{0};
    std::vector<uint8_t> payload(readMidiVlq(chunk));
    if (!payload.empty() &&
        !chunk.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payload.size())))
        throw Exception(LOG_ERROR, "XmiFile", "Incomplete XMIDI system payload");

    createNewEvent(time);
    current->status = status;
    if (status == EV_META)
        current->data[0] = type;
    current->buffer = std::move(payload);
}

// Decode an XMIDI EVNT chunk and return its MIDI timing division.
int32_t XmiFile::decodeXmiEvents(std::istream &chunk)
{
    int32_t time = 0;
    bool end = false;
    int32_t tempo = 500000;
    bool tempoSet = false;

    while (!end && chunk) {
        time = addXmiTicks(time, readXmiDelta(chunk));
        if (chunk.eof())
            break;
        const auto status = static_cast<EventType>(readXmiByte(chunk));
        switch (status & 0xf0) {
        case EV_NOTE_ON:
            convertEvent(chunk, time, status, 3);
            break;

        case EV_NOTE_OFF:
        case EV_POLY_PRESS:
        case EV_CONTROL:
        case EV_PITCH:
            convertEvent(chunk, time, status, 2);
            break;

        case EV_PROG:
        case EV_CHAN_PRES:
            convertEvent(chunk, time, status, 1);
            break;

        case EV_SYSEX: {
            const auto type = status == EV_META ? chunk.peek() : 0;
            end = type == META_EOT;
            if (type == META_TEMPO && tempoSet) {
                readXmiByte(chunk);
                const auto length = readMidiVlq(chunk);
                chunk.ignore(length);
                if (chunk.gcount() != length)
                    throw Exception(LOG_ERROR, "XmiFile", "Incomplete XMIDI tempo event");
                break;
            }

            convertSystemMessage(chunk, time, status);
            if (type == META_TEMPO && current->buffer.size() == 3) {
                const auto& bytes = current->buffer;
                const auto micros = (static_cast<int32_t>(bytes[0]) << 16) |
                                    (static_cast<int32_t>(bytes[1]) << 8) | bytes[2];
                // XMI conversion expands event deltas by three.
                tempo = 3 * micros;
                tempoSet = true;
            }
            break;
        }
        default:
            break;
        }
    }
    return (tempo * 3) / 25000;
}

void XmiFile::writeTrackEvents(std::ostream &dest, const midi_event *first)
{
    int32_t time = 0;
    uint8_t lastStatus = 0;
    bool end = false;
    for (auto *event = first; event && !end; event = event->next) {
        // At most four delta bytes, a status byte, a meta type and
        // four length bytes. Large payloads are written directly below.
        std::array<char, 10> prefix;
        auto* next = appendMidiVlq(prefix.data(), static_cast<uint32_t>(event->time - time));
        time = event->time;
        if (event->status != lastStatus || event->status >= EV_SYSEX)
            *next++ = static_cast<char>(event->status);
        lastStatus = event->status;

        const auto kind = event->status & 0xf0;
        switch (kind) {
        case EV_NOTE_OFF:
        case EV_NOTE_ON:
        case EV_POLY_PRESS:
        case EV_CONTROL:
        case EV_PITCH:
            *next++ = static_cast<char>(event->data[0]);
            *next++ = static_cast<char>(event->data[1]);
            break;

        case EV_PROG:
        case EV_CHAN_PRES:
            *next++ = static_cast<char>(event->data[0]);
            break;

        case EV_SYSEX:
            if (event->status == EV_META) {
                end = event->data[0] == META_EOT;
                *next++ = static_cast<char>(event->data[0]);
            }
            next = appendMidiVlq(next, static_cast<uint32_t>(event->buffer.size()));
            break;

        default:
            break;
        }

        dest.write(prefix.data(), next - prefix.data());
        if (kind == EV_SYSEX && !event->buffer.empty())
            dest.write(reinterpret_cast<const char*>(event->buffer.data()),
                       static_cast<std::streamsize>(event->buffer.size()));
    }
}

int32_t XmiFile::extractTracks()
{
    int32_t 		count = 0;
    int16_t		ppqn;

    IffChunk		chunk = _iff.getChunk();
    if (!_iff.getLevels())
        throw Exception(LOG_ERROR, "XmiFile", "No XMIDI form found");
    // Could be XMIDI
    if(_iff.getType() == ID_FORM) {

	// XDIRless XMIDI, we can handle them here.
	if (_iff.getGroupType() == ID_XMID) {	
	    //cerr << "Warning: XMIDI doesn't have XDIR" << endl;
	    info.tracks = 1;

	} // Not an XMIDI that we recognise
	else if (_iff.getGroupType() != ID_XDIR)
	    throw(Exception(LOG_ERROR, __FUNCTION__, "Not a recognised XMID, expected 'XDIR' or 'XMID' section, got '%s'", ID2string(_iff.getGroupType()).c_str()));
	else {
	    info.tracks = 0;


	    if(chunk->id == ID_INFO)
		info.tracks = chunk->getU16LE();
	    else
		throw(Exception(LOG_ERROR, __FUNCTION__, "Expected 'INFO' section, got '%s'", static_cast<std::string>(*chunk).c_str()));

	    chunk = _iff.next();

	    if(_iff.getType(-2) != ID_CAT)
		throw(Exception(LOG_ERROR, __FUNCTION__, "Not a recognised XMID, expected 'CAT ' section, got '%s'", ID2string(_iff.getType(-2)).c_str()));

	    if(_iff.getGroupType() != ID_XMID)
		throw(Exception(LOG_ERROR, __FUNCTION__, "Chunk id '%s' != 'XMID'", ID2string(_iff.getGroupType()).c_str()));

	}

	// Ok it's an XMID, so pass it to the ExtractCode

	_events.resize(info.tracks);// = new midi_event *[info.tracks];
	timing.resize(info.tracks);

	for(IffChunk chunk = _iff.getChunk(); chunk && count != info.tracks; chunk = _iff.next()) {
	    if(chunk->id != ID_EVNT) {
		continue;
	    }

	    list = nullptr;

	    // Convert it
	    if (!(ppqn = decodeXmiEvents(*chunk))) {
		//cerr << "Unable to convert data" << endl;
		break;
	    }
	    timing[count] = ppqn;
	    _events[count] = list;
	    list = current = nullptr;

	    // Increment Counter
	    count++;
	}


	return 1;

    }

    return 0;	
}

}
