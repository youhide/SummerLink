#include "crypto_mbedtls.h"
#include "mbedtls/md.h"
#include "mbedtls/constant_time.h"
static bool hmac(const uint8_t key[SL_AUTH_KEY],const uint8_t *p,size_t n,uint8_t tag[SL_AUTH_TAG]) {
    const mbedtls_md_info_t *info=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    return info && mbedtls_md_hmac(info,key,SL_AUTH_KEY,p,n,tag)==0;
}
static bool equal(const uint8_t *a,const uint8_t *b,size_t n) {
    return mbedtls_ct_memcmp(a,b,n)==0;
}
const sl_crypto sl_mbedtls_crypto={hmac,equal};
