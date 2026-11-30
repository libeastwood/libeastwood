#include "eastwood/IffFile.h"

#include <sstream>
#include <utility>

namespace eastwood {
namespace {

std::streamoff remainingBytes(std::istream &stream)
{
    const auto start = stream.tellg();
    if (start == std::streampos(-1) || !stream.seekg(0, std::ios::end))
        throw(Exception(LOG_ERROR, __FUNCTION__, "Unable to determine IFF stream length"));
    const auto end = stream.tellg();
    if (end < start || !stream.seekg(start))
        throw(Exception(LOG_ERROR, __FUNCTION__, "Unable to restore IFF stream position"));
    return end - start;
}

std::streamoff groupBytesRemaining(IFFGroupChunk &group)
{
    const auto position = group.tellg();
    if (position == std::streampos(-1) ||
        std::cmp_greater(static_cast<std::streamoff>(position), group.size))
        throw(Exception(LOG_ERROR, __FUNCTION__, "Unable to determine IFF group position"));
    // The group owns a buffer of exactly its declared payload size.
    return static_cast<std::streamoff>(group.size) - static_cast<std::streamoff>(position);
}

uint32_t readIffWord(std::istream &stream)
{
    unsigned char bytes[4];
    if (!stream.read(reinterpret_cast<char*>(bytes), sizeof(bytes)))
        throw(Exception(LOG_ERROR, __FUNCTION__, "Incomplete IFF chunk header"));
    return (static_cast<uint32_t>(bytes[0]) << 24) |
           (static_cast<uint32_t>(bytes[1]) << 16) |
           (static_cast<uint32_t>(bytes[2]) << 8) | bytes[3];
}

std::streambuf *getBuffer(std::istream &stream, size_t size, std::streamoff remaining)
{
    if (!std::in_range<std::streamsize>(size) || std::cmp_greater(size, remaining))
        throw(Exception(LOG_ERROR, __FUNCTION__, "Size is greater than remaining file length"));

    std::string buffer(size, 0);
    if (!stream.read(buffer.data(), static_cast<std::streamsize>(size)))
        throw(Exception(LOG_ERROR, __FUNCTION__, "Incomplete IFF chunk data"));

    return new std::stringbuf(std::move(buffer));
}

} // namespace

std::string ID2string(IFF_ID id)
{
    const uint32_t strBE = htobe32(id);
    return std::string(reinterpret_cast<const char*>(&strBE), sizeof(strBE));
}

IFFChunk::IFFChunk(IStream &stream) : IFFChunk(static_cast<std::istream&>(stream))
{
}

IFFChunk::IFFChunk(std::istream &stream) : id(static_cast<IFF_ID>(readIffWord(stream))), size(readIffWord(stream))
{
    readPayload(stream, remainingBytes(stream));
}

IFFChunk::IFFChunk(uint32_t id, uint32_t size, IStream &stream)
    : IFFChunk(id, size, static_cast<std::istream&>(stream))
{
}

IFFChunk::IFFChunk(uint32_t id, uint32_t size, std::istream &stream)
    : id(static_cast<IFF_ID>(id)), size(size)
{
    readPayload(stream, remainingBytes(stream));
}

void IFFChunk::readPayload(std::istream &stream, std::streamoff available)
{
    std::ios::init(getBuffer(stream, size, available));
}

IFFChunk::~IFFChunk()
{
    delete rdbuf();
}

IFFGroupChunk::IFFGroupChunk(uint32_t id, IStream &stream)
    : IFFGroupChunk(id, static_cast<std::istream&>(stream))
{
}

IFFGroupChunk::IFFGroupChunk(uint32_t id, std::istream &stream) : IFFChunk(), groupId()
{
    constexpr uint32_t typeBytes = 4;
    this->id = static_cast<IFF_ID>(id);
    const auto groupSize = readIffWord(stream);
    if (groupSize < typeBytes)
        throw(Exception(LOG_ERROR, __FUNCTION__, "Incomplete IFF group type"));
    size = groupSize - typeBytes;
    groupId = static_cast<IFF_ID>(readIffWord(stream));
    std::ios::init(getBuffer(stream, size, remainingBytes(stream)));
}

IffFile::IffFile(std::istream &stream) : _stream(stream), _formChunk(), _chunk()
{
    next();
}

IffFile::~IffFile() = default;

IffChunk IffFile::next()
{
    for (;;) {
        while (!_formChunk.empty() && groupBytesRemaining(*_formChunk.back()) == 0)
            _formChunk.pop_back();

        if (_formChunk.empty() && remainingBytes(_stream) == 0) {
            _chunk.reset();
            return {};
        }

        std::istream &stream = _formChunk.empty() ? _stream : *_formChunk.back();
        const auto id = readIffWord(stream);
        switch (id) {
        case ID_FORM:
        case ID_CAT:
        case ID_LIST:
        case ID_PROP:
            _formChunk.push_back(std::make_shared<IFFGroupChunk>(id, stream));
            break;
        default:
            if (_formChunk.empty())
                throw(Exception(LOG_ERROR, __FUNCTION__, "Invalid EA IFF 85 group identifier"));
            auto chunk = std::make_shared<IFFChunk>();
            chunk->id = static_cast<IFF_ID>(id);
            chunk->size = readIffWord(stream);
            const auto available = groupBytesRemaining(*_formChunk.back());
            chunk->readPayload(stream, available);
            // IFF-85's zero pad is outside the payload length. If the next
            // byte is a chunk ID instead, leave it for older unpadded files.
            if ((chunk->size & 1u) && std::cmp_less(chunk->size, available) && stream.peek() == 0)
                stream.get();
            _chunk = std::move(chunk);
            return _chunk;
        }
    }
}

}
