#include <algorithm>
#include <array>
#include <exception>
#include <filesystem>
#include <string>
#include <limits>
#include <memory>

#include "eastwood/StdDef.h"

#include "eastwood/Exception.h"
#include "eastwood/Log.h"
#include "eastwood/PakFile.h"

namespace eastwood {

namespace {

// Keep file-to-file moves bounded and independent of the platform stdio buffer.
constexpr uint32_t transferBlockSize = 64 * 1024;

std::streamoff streamSize(std::istream &stream)
{
    const auto pos = stream.tellg();
    if (pos < 0 || !stream.seekg(0, std::ios::end))
        throw Exception(LOG_ERROR, "PakFile", "Could not seek in PAK archive");
    const auto size = stream.tellg();
    if (size < 0 || !stream.seekg(pos))
        throw Exception(LOG_ERROR, "PakFile", "Could not determine PAK archive size");
    return static_cast<std::streamoff>(size);
}

uint32_t readOffset(std::istream &stream)
{
    unsigned char bytes[4] = {};
    if (!stream.read(reinterpret_cast<char*>(bytes), sizeof(bytes)))
        return 0;
    return static_cast<uint32_t>(bytes[0]) |
        (static_cast<uint32_t>(bytes[1]) << 8) |
        (static_cast<uint32_t>(bytes[2]) << 16) |
        (static_cast<uint32_t>(bytes[3]) << 24);
}

void writeOffset(std::ostream &stream, uint32_t value)
{
    for (unsigned shift = 0; shift < 32; shift += 8)
        stream.put(static_cast<char>((value >> shift) & 0xff));
}

void writePadding(std::ostream &stream, uint32_t count, char value)
{
    static constexpr std::array<char, 16 * 1024> zeros{};
    std::array<char, 256> other;
    std::size_t capacity = zeros.size();
    const char* data = zeros.data();
    if (value != 0) {
        other.fill(value);
        data = other.data();
        capacity = other.size();
    }
    while (count) {
        const auto block = std::min<uint32_t>(count, capacity);
        if (!stream.write(data, block))
            throw Exception(LOG_ERROR, "PakFile", "Could not write PAK padding");
        count -= block;
    }
}

} // namespace

PakFile::PakFile(std::iostream &stream) :
    _mode(std::ios::in), _currentFile(), _stream(stream), _fileEntries(),
    _fileNames()
{
    readIndex();
}

PakFile::~PakFile() noexcept
{
    try {
        close();
    } catch (...) {
        // An explicit close reports a failed write. Destruction releases the member.
    }
}

void PakFile::close()
{
    if (!is_open())
        return;

    std::unique_ptr<std::streambuf> member(rdbuf());
    const bool writing = (_mode & std::ios::out) != 0;
    try {
        if (writing)
            finishWrite();
    } catch (...) {
        std::ios::init(nullptr);
        _mode = std::ios::in;
        throw;
    }
    std::ios::init(nullptr);
    _mode = std::ios::in;
}

void PakFile::finishWrite()
{
    clear();
    const auto size = sizep();
    if (size < 0 || static_cast<uint64_t>(size) > std::numeric_limits<uint32_t>::max())
        throw Exception(LOG_ERROR, "PakFile::close", "Unsupported PAK member size");

    seekg(0, std::ios::beg);
    writeIndex(_fileEntries.at(_fileNames.front()).first);
    auto &entry = _currentFile->second;
    if (size != entry.second) {
        if (size < entry.second)
            removeBytes(entry.first, entry.second - size);
        else
            insertPadding(entry.first, size - entry.second);
        entry.second = size;
        writeIndex(_fileEntries.at(_fileNames.front()).first);
    }

    _stream.seekp(entry.first, std::ios::beg);
    std::array<char, transferBlockSize> buffer;
    for (auto remaining = size; remaining > 0;) {
        const auto count = std::min<std::streamoff>(remaining, transferBlockSize);
        if (!read(buffer.data(), count) || !_stream.write(buffer.data(), count))
            throw Exception(LOG_ERROR, "PakFile::close", "Could not write PAK member");
        remaining -= count;
    }
    if (!_stream.flush())
        throw Exception(LOG_ERROR, "PakFile::close", "Could not flush PAK archive");
}

// This function will check if the string is a valid 8.3 filename
// See http://en.wikipedia.org/wiki/8.3_filename
static inline bool validateFileName(std::string &fileName)
{
    char legalNonAlphaNum[] = { '!', '#', '$', '%', '&', '\'', '(', ')', '-',
       '@', '^', '_', '`', '{', '}', '~', ' ' };
    bool delimFound = false;
    size_t delim = fileName.find_first_of(".");
    if((fileName.size() > 8 && delim > 8) ||
            (++delim && fileName.substr(delim).size() > 3))
        return false;
    for(std::string::iterator it = fileName.begin();
            it != fileName.end(); ++it) {
        if(*it == '.') {
            if(delimFound)
                return false;
            delimFound = true;
        } else if(!isalnum(*it)) {
            bool legalChar = false;
            for(uint8_t i = 0; i < sizeof(legalNonAlphaNum) && !legalChar; i++)
                if(legalNonAlphaNum[i] == *it)
                    legalChar = true;
            if(!legalChar)
                return false;
        }
    }
    return true;
}

void PakFile::open(std::string fileName, std::ios::openmode mode)
{
    close();

    if(!validateFileName(fileName))
        throw(FileException(LOG_ERROR, fileName.c_str(), std::move("Filename must be DOS-style (8.3 format)")));

    std::transform( fileName.begin(), fileName.end(), fileName.begin(), ::toupper );

    _mode |= mode;
    _currentFile = _fileEntries.find(fileName);
    if(_currentFile != _fileEntries.end()) {
        _stream.seekg(_currentFile->second.first, std::ios::beg);
        if(_mode & std::ios::trunc)
            std::ios::init(new std::stringbuf(_mode));
        else {
            std::string buffer;
            const auto size = _currentFile->second.second;
            bool complete = true;
            if (size) {
#if defined(__cpp_lib_string_resize_and_overwrite) && __cpp_lib_string_resize_and_overwrite >= 202110L
                // Reading fills the entire buffer; there is no need to zero it first.
                std::exception_ptr failure;
                buffer.resize_and_overwrite(size, [&](char* data, std::size_t count) noexcept {
                    try {
                        complete = static_cast<bool>(_stream.read(data, count));
                    } catch (...) {
                        // The callback must not throw, but callers can enable stream exceptions.
                        complete = false;
                        failure = std::current_exception();
                    }
                    return complete ? count : std::size_t{0};
                });
                if (failure)
                    std::rethrow_exception(failure);
#else
                buffer.resize(size);
                complete = static_cast<bool>(_stream.read(buffer.data(), size));
#endif
            }
            if (!complete)
                throw FileException(LOG_ERROR, "PakFile::open", fileName, "Could not read PAK member");
            std::ios::init(new std::stringbuf(std::move(buffer), _mode));
        }
    } else if(_mode & std::ios_base::out) {
        _fileNames.push_back(fileName);
        _stream.seekg(0, std::ios::end);
        _fileEntries.insert(std::make_pair(fileName, FileEntry(static_cast<uint32_t>(_stream.tellg()), 0)));
        _currentFile = _fileEntries.find(fileName);
        std::ios::init(new std::stringbuf(_mode));
    } else
        throw(FileNotFoundException(LOG_ERROR, fileName));
}

bool PakFile::erase(std::string fileName)
{
    std::transform( fileName.begin(), fileName.end(), fileName.begin(), ::toupper );

    _currentFile = _fileEntries.find(fileName);
    if(_currentFile == _fileEntries.end())
        return false;
    const uint32_t startOffset = _fileEntries[_fileNames[0]].first;
    removeBytes(_currentFile->second.first, _currentFile->second.second);
    for(std::vector<std::string>::iterator it = _fileNames.begin();
            it != _fileNames.end(); ++it) {
        if(*it == fileName) {
            _fileNames.erase(it);
            break;
        }
    }
    _fileEntries.erase(_currentFile);
    writeIndex(startOffset);

    return true;
}

int32_t PakFile::sizediff()
{
    int32_t actualSize;
    if(!_fileNames.empty()) {
        FileEntry &entry = _fileEntries[_fileNames.back()];
        actualSize = (entry.first + entry.second);
    } else
        actualSize = 0;
    return (actualSize - streamSize(_stream));
}


void PakFile::insertPadding(uint32_t offset, uint32_t n, const char padbyte)
{
    std::array<char, transferBlockSize> buf;
    _stream.seekp(0, std::ios::end);
    const std::streamoff end = _stream.tellp();
    if (end < offset || static_cast<uint64_t>(end) + n > std::numeric_limits<uint32_t>::max())
        throw Exception(LOG_ERROR, "PakFile", "Could not grow PAK archive");
    uint32_t left = static_cast<uint32_t>(end) - offset;

    writePadding(_stream, n, padbyte);
    uint32_t roffset = static_cast<uint32_t>(end);
    while(left > 0) {
	const auto nb = std::min(left, transferBlockSize);
        roffset -= nb;
        if (!_stream.seekg(roffset, std::ios::beg) || !_stream.read(buf.data(), nb) ||
            !_stream.seekp(roffset + n, std::ios::beg) || !_stream.write(buf.data(), nb))
            throw Exception(LOG_ERROR, "PakFile", "Could not move PAK data");
        left -= nb;
    }
    _stream.seekp(offset, std::ios::beg);
    writePadding(_stream, n, padbyte);

}

void PakFile::removeBytes(uint32_t offset, uint32_t n)
{
    std::array<char, transferBlockSize> buf;
    _stream.seekp(0, std::ios::end);
    const std::streamoff end = _stream.tellp();
    if (end < 0 || static_cast<uint64_t>(end) < static_cast<uint64_t>(offset) + n)
        throw Exception(LOG_ERROR, "PakFile", "Could not shrink PAK archive");
    uint32_t left = static_cast<uint32_t>(end) - (offset + n);

    while(left) {
        const auto nb = std::min(left, transferBlockSize);

        _stream.seekg((offset + n), std::ios::beg);
        if (!_stream.read(buf.data(), nb) || !_stream.seekp(offset, std::ios::beg) ||
            !_stream.write(buf.data(), nb))
            throw Exception(LOG_ERROR, "PakFile", "Could not move PAK data");
        left -= nb;
        offset += nb;
    }
    _stream.seekp(end - static_cast<std::streamoff>(n));
    writePadding(_stream, n, 0);

}

void PakFile::readIndex()
{
    if(!streamSize(_stream))
        return;
    char name[256];
    uint32_t offset = readOffset(_stream);

    while(offset) {
        uint32_t start = offset,
                 size;

	_stream.getline(name, 256, 0);
        LOG_DEBUG("Found file %s", name);

        size = ((offset = readOffset(_stream)) != 0 ? offset : streamSize(_stream)) - start;
        _fileEntries.insert(make_pair(name, FileEntry(start, size)));
        _fileNames.push_back(name);
    }
}

void PakFile::writeIndex(uint32_t firstOffset)
{
    int32_t move;
    uint32_t offset = sizeof(uint32_t);
    uint32_t size = 0;
    for(std::vector<std::string>::const_iterator it = _fileNames.begin();
            it != _fileNames.end(); ++it) {
        offset += sizeof(uint32_t) + it->size() + 1;
    }

    if(streamSize(_stream) && (move = offset - firstOffset)) {
        if(move < 0)
            removeBytes(offset, std::abs(move));
        else
            insertPadding(firstOffset, move);
    }

    _stream.seekp(0, std::ios::beg);
    for(std::vector<std::string>::const_iterator it = _fileNames.begin();
            it != _fileNames.end(); ++it) {
        FileEntry &entry = _fileEntries[*it];
        
        entry.first = (offset += size);
        size = entry.second;

        writeOffset(_stream, entry.first);
        _stream.write(it->c_str(), it->size());
        _stream.put(0);
    }
    writeOffset(_stream, 0);
    if (!_stream)
        throw Exception(LOG_ERROR, "PakFile", "Could not write PAK index");
}

bool truncateFile(const char *fileName, uint32_t size)
{
    return truncateFilePath(std::filesystem::path(fileName), size);
}

bool truncateFilePath(const std::filesystem::path &path, uint32_t size)
{
    std::error_code error;
    const auto oldSize = std::filesystem::file_size(path, error);
    if (error || oldSize < size)
        return false;
    std::filesystem::resize_file(path, oldSize - size, error);
    return !error;
}

}
// vim:ts=8:sw=4:et
