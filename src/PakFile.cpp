#include <filesystem>

#include "eastwood/StdDef.h"

#include "eastwood/Exception.h"
#include "eastwood/Log.h"
#include "eastwood/PakFile.h"

namespace eastwood {

namespace {

std::streamoff streamSize(std::istream &stream)
{
    const auto pos = stream.tellg();
    stream.seekg(0, std::ios::end);
    const auto size = stream.tellg();
    stream.seekg(pos);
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

} // namespace

PakFile::PakFile(std::iostream &stream) :
    _mode(std::ios::in), _currentFile(), _stream(stream), _fileEntries(),
    _fileNames()
{
    readIndex();
}

PakFile::~PakFile()
{
    close();
}

void PakFile::close() {
    if(is_open()) {
        if(_mode & std::ios_base::out) {
            uint32_t size = sizep();
            char buf[BUFSIZ];
            memset(buf, 0, BUFSIZ);
            seekg(0, std::ios::beg);
            writeIndex(_fileEntries[_fileNames[0]].first);
            if(size != _currentFile->second.second) {
                if(size < _currentFile->second.second)
                    removeBytes(_currentFile->second.first, _currentFile->second.second - size);
                else
                    insertPadding(_currentFile->second.first, size - _currentFile->second.second);
                _currentFile->second.second = size;
                writeIndex(_fileEntries[_fileNames[0]].first);
            }

            _stream.seekp(_currentFile->second.first, std::ios::beg);
            while(size) {
                uint32_t n = (size < BUFSIZ) ? size : BUFSIZ;
                read(buf, n);
                _stream.write(buf, n);
                size -= n;
            }
        }
        delete rdbuf();
        std::ios::init(nullptr);
        _mode = std::ios::in;
    }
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
            std::string buffer(_currentFile->second.second, 0);
            _stream.read(const_cast<char*>(reinterpret_cast<const char*>(buffer.data())), buffer.size());
            std::ios::init(new std::stringbuf(buffer, _mode));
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
    char buf[BUFSIZ];
    _stream.seekp(0, std::ios::end);
    std::streampos end = _stream.tellp();
    uint32_t left = static_cast<uint32_t>(end) - offset;

    for(uint32_t i = 0; i < n; i++)
	_stream.put(padbyte);
    uint32_t roffset = static_cast<uint32_t>(end);
    while(left > 0) {
	uint32_t nb = (left < BUFSIZ) ? left : BUFSIZ;
        roffset -= nb;
        _stream.seekg(roffset, std::ios::beg);
	_stream.read(buf, nb);
        _stream.seekp(roffset + n, std::ios::beg);
        _stream.write(buf, nb);
        left -= nb;
    }
    _stream.seekp(offset, std::ios::beg);
    for(uint32_t i = 0; i < n; i++)
	_stream.put(padbyte);    

}

void PakFile::removeBytes(uint32_t offset, uint32_t n)
{
    char buf[BUFSIZ];
    _stream.seekp(0, std::ios::end);
    std::streampos end = _stream.tellp();
    uint32_t left = (static_cast<uint32_t>(end) - (offset + n));

    while(left) {
        uint32_t nb = (left < BUFSIZ) ? left : BUFSIZ;

        _stream.seekg((offset + n), std::ios::beg);
        _stream.read(buf, nb);
        _stream.seekp(offset, std::ios::beg);
        _stream.write(buf, nb);
        left -= nb;
        offset += nb;
    }
    _stream.seekp(end - static_cast<std::streamoff>(n));
    for (uint32_t i = 0; i < n && _stream; ++i)
        _stream.put(0);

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
