#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// 析构时清零的定长密钥
template<size_t N>
class SecretKey
{
public:
	SecretKey() = default;
	~SecretKey();
	SecretKey(const SecretKey&) = delete;
	SecretKey& operator=(const SecretKey&) = delete;

	uint8_t* data() { return bytes.data(); }
	const uint8_t* data() const { return bytes.data(); }
	static constexpr size_t size() { return N; }

private:
	std::array<uint8_t, N> bytes{};
};
using Key256 = SecretKey<32>;

void RandomBytes(void* output, size_t size);
// [0, bound) 内均匀分布，无取模偏差
uint32_t RandomBelow(uint32_t bound);
std::string NewUuid();
std::string ToHex(std::span<const uint8_t> bytes);

struct Argon2Params
{
	uint32_t memoryKiB = 256 * 1024;
	uint32_t iterations = 3;
	// 单线程计算，多通道只会方便攻击者并行
	uint32_t lanes = 1;
};

using Salt = std::array<uint8_t, 16>;
using GcmNonce = std::array<uint8_t, 12>;
using WrappedKey = std::array<uint8_t, 32 + 16>;	// 密文 + 认证标签

void DeriveKey(std::string_view password, const Salt& salt, const Argon2Params& params, Key256& output);
WrappedKey WrapKey(const Key256& wrappingKey, const GcmNonce& nonce, std::string_view aad, const Key256& key);
// 认证失败返回 false
bool UnwrapKey(const Key256& wrappingKey, const GcmNonce& nonce, std::string_view aad, const WrappedKey& wrapped, Key256& output);
