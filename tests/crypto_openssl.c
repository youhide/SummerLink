#include "crypto_openssl.h"
#include <openssl/hmac.h>
#include <openssl/crypto.h>
static bool hmac(const uint8_t key[SL_AUTH_KEY],const uint8_t *p,size_t n,uint8_t tag[SL_AUTH_TAG]) {
    unsigned int length=0;
    return HMAC(EVP_sha256(),key,SL_AUTH_KEY,p,n,tag,&length)!=NULL && length==SL_AUTH_TAG;
}
static bool equal(const uint8_t *a,const uint8_t *b,size_t n){return CRYPTO_memcmp(a,b,n)==0;}
const sl_crypto sl_test_openssl={hmac,equal};
