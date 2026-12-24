#include "Crypto.h"
#include <memory>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/params.h>
#include <openssl/rand.h>
#include <stdexcept>

namespace
{
	void Check(bool ok, const char* operation)
	{
		if (ok) return;
		char reason[256];
		ERR_error_string_n(ERR_get_error(), reason, sizeof(reason));
		throw std::runtime_error(std::string(operation) + " failed: " + reason);
	}

	using CipherContext = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

	CipherContext NewCipherContext()
	{
		CipherContext context(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
		Check(context != nullptr, "EVP_CIPHER_CTX_new");
		return context;
	}
}

template<size_t N>
SecretKey<N>::~SecretKey()
{
	OPENSSL_cleanse(bytes.data(), N);
}
template class SecretKey<32>;

void RandomBytes(void* output, size_t size)
{
	Check(RAND_bytes(static_cast<unsigned char*>(output), static_cast<int>(size)) == 1, "RAND_bytes");
}

uint32_t RandomBelow(uint32_t bound)
{
	// 丢弃落在末尾不完整区间里的值
	const uint64_t range = uint64_t(1) << 32;
	const uint64_t limit = range - range % bound;
	uint32_t value;
	do
	{
		RandomBytes(&value, sizeof(value));
	} while (value >= limit);
	return value % bound;
}

std::string NewUuid()
{
	std::array<uint8_t, 16> bytes;
	RandomBytes(bytes.data(), bytes.size());
	bytes[6] = (bytes[6] & 0x0F) | 0x40;
	bytes[8] = (bytes[8] & 0x3F) | 0x80;
	auto uuid = ToHex(bytes);
	for (size_t position : { 20, 16, 12, 8 }) uuid.insert(position, "-");
	return uuid;
}

std::string ToHex(std::span<const uint8_t> bytes)
{
	const char* digits = "0123456789abcdef";
	std::string result;
	result.reserve(bytes.size() * 2);
	for (auto byte : bytes)
	{
		result += digits[byte >> 4];
		result += digits[byte & 0x0F];
	}
	return result;
}

void DeriveKey(std::string_view password, const Salt& salt, const Argon2Params& params, Key256& output)
{
	uint32_t memory = params.memoryKiB, iterations = params.iterations, lanes = params.lanes;
	std::unique_ptr<EVP_KDF, decltype(&EVP_KDF_free)> kdf(EVP_KDF_fetch(nullptr, "ARGON2ID", nullptr), EVP_KDF_free);
	Check(kdf != nullptr, "EVP_KDF_fetch(ARGON2ID)");
	std::unique_ptr<EVP_KDF_CTX, decltype(&EVP_KDF_CTX_free)> context(EVP_KDF_CTX_new(kdf.get()), EVP_KDF_CTX_free);
	Check(context != nullptr, "EVP_KDF_CTX_new");

	OSSL_PARAM arguments[] = {
		OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_PASSWORD, const_cast<char*>(password.data()), password.size()),
		OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT, const_cast<uint8_t*>(salt.data()), salt.size()),
		OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_MEMCOST, &memory),
		OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ITER, &iterations),
		OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_LANES, &lanes),
		OSSL_PARAM_construct_end(),
	};
	Check(EVP_KDF_derive(context.get(), output.data(), output.size(), arguments) == 1, "Argon2id");
}

WrappedKey WrapKey(const Key256& wrappingKey, const GcmNonce& nonce, std::string_view aad, const Key256& key)
{
	WrappedKey wrapped;
	int length = 0;
	auto context = NewCipherContext();
	Check(EVP_EncryptInit_ex2(context.get(), EVP_aes_256_gcm(), wrappingKey.data(), nonce.data(), nullptr) == 1, "AES-256-GCM init");
	Check(EVP_EncryptUpdate(context.get(), nullptr, &length, reinterpret_cast<const uint8_t*>(aad.data()), static_cast<int>(aad.size())) == 1, "AES-256-GCM aad");
	Check(EVP_EncryptUpdate(context.get(), wrapped.data(), &length, key.data(), static_cast<int>(key.size())) == 1, "AES-256-GCM encrypt");
	Check(EVP_EncryptFinal_ex(context.get(), wrapped.data() + length, &length) == 1, "AES-256-GCM final");
	Check(EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_AEAD_GET_TAG, 16, wrapped.data() + key.size()) == 1, "AES-256-GCM tag");
	return wrapped;
}

bool UnwrapKey(const Key256& wrappingKey, const GcmNonce& nonce, std::string_view aad, const WrappedKey& wrapped, Key256& output)
{
	int length = 0;
	auto context = NewCipherContext();
	Check(EVP_DecryptInit_ex2(context.get(), EVP_aes_256_gcm(), wrappingKey.data(), nonce.data(), nullptr) == 1, "AES-256-GCM init");
	Check(EVP_DecryptUpdate(context.get(), nullptr, &length, reinterpret_cast<const uint8_t*>(aad.data()), static_cast<int>(aad.size())) == 1, "AES-256-GCM aad");
	Check(EVP_DecryptUpdate(context.get(), output.data(), &length, wrapped.data(), static_cast<int>(output.size())) == 1, "AES-256-GCM decrypt");
	Check(EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_AEAD_SET_TAG, 16, const_cast<uint8_t*>(wrapped.data() + output.size())) == 1, "AES-256-GCM tag");
	return EVP_DecryptFinal_ex(context.get(), output.data() + length, &length) == 1;
}
