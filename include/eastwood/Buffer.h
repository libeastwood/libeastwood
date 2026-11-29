#ifndef EASTWOOD_BUFFER_H
#define EASTWOOD_BUFFER_H

#include "eastwood/StdDef.h"

namespace eastwood {

enum BufferAllocator {
    BufMalloc,
    BufNew,
    BufNewArray
};

template <typename T>
class Buffer
{
    public:
	inline Buffer(T* buffer, BufferAllocator alloc = BufNewArray) :
	    _buffer(buffer), _alloc(alloc) {}

        Buffer(const Buffer&) = delete;
        Buffer& operator=(const Buffer&) = delete;

	inline virtual ~Buffer() {
	    if(_buffer)
    		switch(_alloc) {
    		    case BufMalloc:
    			free(_buffer);
    			break;
    		    case BufNew:
    			delete _buffer;
    			break;
    		    case BufNewArray:
		    default:
    			delete [] _buffer;
    			break;
    		}
	};

	inline virtual operator T*() {
	    return _buffer;
	}

    private:
	T* _buffer;
	BufferAllocator _alloc;
};

typedef Buffer<uint8_t> Bytes;
typedef std::shared_ptr<Bytes> BytesPtr;
}

#endif // EASTWOOD_BUFFER_H
