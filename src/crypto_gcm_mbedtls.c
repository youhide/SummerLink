#include "crypto_gcm_mbedtls.h"
#include "mbedtls/gcm.h"
#include "provision.h"
static bool seal(const uint8_t key[SL_AUTH_KEY],const uint8_t iv[SL_REMOTE_IV],
    const uint8_t *aad,size_t aad_len,const uint8_t *plain,size_t len,uint8_t *cipher,uint8_t tag[SL_REMOTE_TAG]){
    mbedtls_gcm_context ctx;mbedtls_gcm_init(&ctx);
    bool ok=mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256)==0&&
        mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,len,iv,SL_REMOTE_IV,aad,aad_len,plain,cipher,SL_REMOTE_TAG,tag)==0;
    mbedtls_gcm_free(&ctx);return ok;
}
static bool open_tag(const uint8_t key[SL_AUTH_KEY],const uint8_t iv[SL_REMOTE_IV],
    const uint8_t *aad,size_t aad_len,const uint8_t *cipher,size_t len,const uint8_t tag[SL_REMOTE_TAG],uint8_t *plain){
    mbedtls_gcm_context ctx;mbedtls_gcm_init(&ctx);
    bool ok=mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256)==0&&
        mbedtls_gcm_auth_decrypt(&ctx,len,iv,SL_REMOTE_IV,aad,aad_len,tag,SL_REMOTE_TAG,cipher,plain)==0;
    mbedtls_gcm_free(&ctx);if(!ok)sl_secure_clear(plain,len);return ok;
}
const sl_gcm sl_mbedtls_gcm={seal,open_tag};
