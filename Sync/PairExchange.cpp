#include "PairExchange.h"
#include "vault/Crypto.h"

namespace
{
	constexpr size_t NonceSize = 32;

	std::string RandomNonce()
	{
		std::string nonce(NonceSize, '\0');
		RandomBytes(nonce.data(), nonce.size());
		return nonce;
	}

	std::string Commitment(const std::string& nonce)
	{
		return Sha256("gacpass-pair-commit" + nonce);
	}
}

void PairExchange::Start(Channel& channel)
{
	nonce = RandomNonce();
	if (channel.IsOutgoing())
	{
		channel.Send(MessageType::PairCommit, Commitment(nonce));
		expected = MessageType::PairNonce;
	}
}

std::string PairExchange::Handle(Channel& channel, const std::string& certificate, const Message& message)
{
	if (message.type != expected) throw ProtocolError("Received an unexpected message.");
	if (message.body.size() != NonceSize) throw ProtocolError("Received an invalid message.");
	if (expected == MessageType::PairCommit)
	{
		commit = message.body;
		channel.Send(MessageType::PairNonce, nonce);
		expected = MessageType::PairReveal;
		return {};
	}
	if (expected == MessageType::PairNonce) channel.Send(MessageType::PairReveal, nonce);
	else if (Commitment(message.body) != commit) throw ProtocolError("The other device changed its random number.");

	auto& initiatorNonce = channel.IsOutgoing() ? nonce : message.body;
	auto& responderNonce = channel.IsOutgoing() ? message.body : nonce;
	auto own = Sha256(certificate), other = Sha256(channel.GetPeerCertificate());
	auto digest = Sha256("gacpass-pair-code"
		+ (channel.IsOutgoing() ? own + other : other + own)
		+ initiatorNonce + responderNonce + channel.SessionBinding());
	uint64_t value = 0;
	for (int i = 0; i < 8; i++) value = value << 8 | static_cast<uint8_t>(digest[i]);
	auto digits = std::to_string(value % 1000000);
	return std::string(6 - digits.size(), '0') + digits;
}
