#include "crypt.h"

#include <openssl/evp.h>
#include <openssl/provider.h>

#include <cstring>
#include <memory>
#include <vector>

namespace {
OSSL_PROVIDER *g_legacy = nullptr;
OSSL_PROVIDER *g_default = nullptr;
}

bool HeadlessCryptInit()
{
	g_legacy = OSSL_PROVIDER_load(nullptr, "legacy");
	g_default = OSSL_PROVIDER_load(nullptr, "default");
	return g_legacy != nullptr && g_default != nullptr;
}

void HeadlessCryptShutdown()
{
	if (g_legacy) {
		OSSL_PROVIDER_unload(g_legacy);
		g_legacy = nullptr;
	}
	if (g_default) {
		OSSL_PROVIDER_unload(g_default);
		g_default = nullptr;
	}
}

size_t HeadlessCryptPaddedSize(size_t in_len)
{
	if (in_len == 0) {
		return 8;
	}
	if (in_len % 8 == 0) {
		return in_len;
	}
	return ((in_len / 8) + 1) * 8;
}

bool HeadlessCryptBlock(const char *in, size_t in_len, char *out, bool encrypt)
{
	if (!encrypt && in_len && in_len % 8 != 0) {
		return false;
	}

	unsigned char key[8] = {0};
	unsigned char iv[8] = {0};
	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
	if (!ctx) {
		return false;
	}

	bool ok = EVP_CipherInit_ex2(ctx, EVP_des_cbc(), key, iv, encrypt ? 1 : 0, nullptr) == 1;
	if (ok) {
		EVP_CIPHER_CTX_set_padding(ctx, 0);
		const unsigned char *src = reinterpret_cast<const unsigned char *>(in);
		size_t src_len = in_len;
		std::unique_ptr<unsigned char[]> padded;
		if (encrypt && in_len % 8 != 0) {
			src_len = HeadlessCryptPaddedSize(in_len);
			padded.reset(new unsigned char[src_len]());
			memcpy(padded.get(), in, in_len);
			src = padded.get();
		}
		int out_len = 0;
		int final_len = 0;
		ok = EVP_CipherUpdate(ctx, reinterpret_cast<unsigned char *>(out), &out_len, src, static_cast<int>(src_len)) == 1
			&& EVP_CipherFinal_ex(ctx, reinterpret_cast<unsigned char *>(out) + out_len, &final_len) == 1;
	}
	EVP_CIPHER_CTX_free(ctx);
	return ok;
}
