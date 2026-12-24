#pragma once
#include <string>

// 生成 length 个字符的随机密码，其中 specialLength 个是特殊字符（不超过 length），位置随机
std::string GeneratePassword(int length, int specialLength);
// 这样生成的密码相当于多少位随机数，不计符号的位置
double PasswordBits(int length, int specialLength);
