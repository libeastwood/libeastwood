#include <eastwood/CApi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int okay, const char* why)
{
    if (!okay) { fprintf(stderr, "C API: %s\n", why); exit(1); }
}
int main(void)
{
    eastwood_c_buffer out = {NULL,0};
    const uint8_t pixels[] = {42,0,0,0,17,0};
    const uint8_t expected2[] = {42,0,3,17,0,1};
    check(eastwood_c_api_version()==1,"ABI version");
    check(eastwood_c_encode_format2(pixels,6,&out)==EASTWOOD_C_OK,"Format2 status");
    check(out.size==sizeof(expected2) && !memcmp(out.data,expected2,out.size),"Format2 bytes");
    eastwood_c_buffer_free(&out);
    check(!out.data && !out.size,"free resets output");
    const uint8_t prev[] = {1,2,3,4}, next[] = {1,2,2,4};
    const uint8_t expected40[] = {0x82,1,1,0x80,0,0};
    check(eastwood_c_encode_format40(prev,next,4,&out)==EASTWOOD_C_OK,"Format40 status");
    check(out.size==sizeof(expected40) && !memcmp(out.data,expected40,out.size),"Format40 bytes");
    eastwood_c_buffer_free(&out);
    const uint8_t repeated[] = {7,7,7,7,7};
    const uint8_t expected80[] = {0xfe,5,0,7,0x80};
    check(eastwood_c_encode_format80(repeated,5,&out)==EASTWOOD_C_OK,"Format80 status");
    check(out.size==sizeof(expected80) && !memcmp(out.data,expected80,out.size),"Format80 bytes");
    eastwood_c_buffer_free(&out);
    check(eastwood_c_encode_format2(NULL,0,&out)==EASTWOOD_C_OK && !out.size,"empty Format2");
    check(eastwood_c_encode_format40(NULL,NULL,0,&out)==EASTWOOD_C_OK && out.size==3,"empty Format40");
    eastwood_c_buffer_free(&out);
    check(eastwood_c_encode_format80(NULL,0,&out)==EASTWOOD_C_OK &&
          out.size==1 && out.data[0]==0x80,"empty Format80");
    eastwood_c_buffer_free(&out);
    check(eastwood_c_encode_format80(NULL,1,&out)==EASTWOOD_C_INVALID_ARGUMENT &&
          !out.size && !out.data,"null input rejected");
    check(eastwood_c_encode_format2(pixels,6,NULL)==EASTWOOD_C_INVALID_ARGUMENT,
          "null output rejected");
    puts("C encoder API passed");
    return 0;
}
