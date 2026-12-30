#pragma once
#include "Channel.h"

// 设备和浏览器共用的承诺、揭示与短码计算。每次配对只用一次。
class PairExchange
{
public:
	void Start(Channel& channel);
	// 未完成返回空串。返回短码后由调用方处理用户确认。
	std::string Handle(Channel& channel, const std::string& certificate, const Message& message);

private:
	MessageType expected = MessageType::PairCommit;
	std::string nonce;
	std::string commit;
};
