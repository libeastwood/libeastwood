/* ISO C consumer of libeastwood's versioned encoder API. */
#include <eastwood/CApi.h>
#include <stdio.h>

int main(void)
{
    const unsigned char image[]={7,7,7,7,7,4,3,2,1};
    eastwood_c_buffer stream={NULL,0};
    if (eastwood_c_api_version()!=1 ||
        eastwood_c_encode_format80(image,sizeof(image),&stream)!=EASTWOOD_C_OK)
        return 1;
    printf("Compressed %zu bytes to %zu Format80 bytes\n",
           sizeof(image),stream.size);
    eastwood_c_buffer_free(&stream);
    return 0;
}
