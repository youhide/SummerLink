#include "crypto_gcm_openssl.h"
#include <openssl/evp.h>
#include <limits.h>
#include "provision.h"
static bool seal(const uint8_t key[SL_AUTH_KEY],const uint8_t iv[SL_REMOTE_IV],
    const uint8_t *aad,size_t aad_len,const uint8_t *plain,size_t len,uint8_t *cipher,uint8_t tag[SL_REMOTE_TAG]){
    if(aad_len>INT_MAX||len>INT_MAX)return false;
    EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();if(!ctx)return false;
    int n=0,total=0,final=0;uint8_t last[16];
    bool ok=EVP_EncryptInit_ex(ctx,EVP_aes_256_gcm(),NULL,NULL,NULL)==1&&
        EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_IVLEN,SL_REMOTE_IV,NULL)==1&&
        EVP_EncryptInit_ex(ctx,NULL,NULL,key,iv)==1&&
        EVP_EncryptUpdate(ctx,NULL,&n,aad,(int)aad_len)==1&&
        EVP_EncryptUpdate(ctx,cipher,&total,plain,(int)len)==1&&total==(int)len&&
        EVP_EncryptFinal_ex(ctx,last,&final)==1&&final==0&&
        EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,SL_REMOTE_TAG,tag)==1;
    EVP_CIPHER_CTX_free(ctx);sl_secure_clear(last,sizeof last);return ok;
}
static bool open_tag(const uint8_t key[SL_AUTH_KEY],const uint8_t iv[SL_REMOTE_IV],
    const uint8_t *aad,size_t aad_len,const uint8_t *cipher,size_t len,const uint8_t tag[SL_REMOTE_TAG],uint8_t *plain){
    if(aad_len>INT_MAX||len>INT_MAX)return false;
    EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();if(!ctx)return false;
    int n=0,total=0,final=0;uint8_t last[16];
    bool ok=EVP_DecryptInit_ex(ctx,EVP_aes_256_gcm(),NULL,NULL,NULL)==1&&
        EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_IVLEN,SL_REMOTE_IV,NULL)==1&&
        EVP_DecryptInit_ex(ctx,NULL,NULL,key,iv)==1&&
        EVP_DecryptUpdate(ctx,NULL,&n,aad,(int)aad_len)==1&&
        EVP_DecryptUpdate(ctx,plain,&total,cipher,(int)len)==1&&total==(int)len&&
        EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,SL_REMOTE_TAG,(void *)tag)==1&&
        EVP_DecryptFinal_ex(ctx,last,&final)==1&&final==0;
    EVP_CIPHER_CTX_free(ctx);sl_secure_clear(last,sizeof last);if(!ok)sl_secure_clear(plain,len);return ok;
}
const sl_gcm sl_openssl_gcm={seal,open_tag};
