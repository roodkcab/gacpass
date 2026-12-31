#pragma once
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#include "vault/Crypto.h"
#else
#include <unistd.h>
#endif

using TestMap = std::map<std::string, std::function<void()>>;
inline TestMap& Tests()
{
	static TestMap tests;
	return tests;
}

#define TEST(NAME)																\
	static void Test_##NAME();													\
	static const bool Registered_##NAME = Tests().emplace(#NAME, Test_##NAME).second;	\
	static void Test_##NAME()

template<typename A, typename B>
void CheckEqual(const A& actual, const B& expected, const char* expression, int line)
{
	if (actual == expected) return;
	std::ostringstream message;
	message << "line " << line << ": " << expression << " = [" << actual << "], expected [" << expected << "]";
	throw std::runtime_error(message.str());
}
#define CHECK_EQ(ACTUAL, EXPECTED) CheckEqual(ACTUAL, EXPECTED, #ACTUAL, __LINE__)

// 每个测试用独立的临时目录，结束时删除
class TempDir
{
public:
	TempDir()
	{
#ifdef _WIN32
		path = std::filesystem::temp_directory_path() / ("gacpass-test-" + NewUuid());
		if (!std::filesystem::create_directory(path)) throw std::runtime_error("cannot create test directory");
#else
		std::string pattern = (std::filesystem::temp_directory_path() / "gacpass-test-XXXXXX").string();
		if (!mkdtemp(pattern.data())) throw std::runtime_error("mkdtemp failed");
		path = pattern;
#endif
	}
	~TempDir() { std::filesystem::remove_all(path); }
	TempDir(const TempDir&) = delete;
	TempDir& operator=(const TempDir&) = delete;
	operator const std::filesystem::path&() const { return path; }
	std::filesystem::path operator/(const char* name) const { return path / std::filesystem::u8path(name); }

private:
	std::filesystem::path path;
};

// 参数是测试名，由 ctest 逐个传入
inline int RunTest(int argc, char** argv)
{
	auto test = argc == 2 ? Tests().find(argv[1]) : Tests().end();
	if (test == Tests().end())
	{
		for (auto& [name, _] : Tests()) std::cout << name << "\n";
		return 2;
	}
	try
	{
		test->second();
	}
	catch (const std::exception& error)
	{
		std::cout << "FAIL " << test->first << ": " << error.what() << "\n";
		return 1;
	}
	std::cout << "PASS " << test->first << "\n";
	return 0;
}
