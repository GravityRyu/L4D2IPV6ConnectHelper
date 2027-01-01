#include "Relay.hpp"

#include <charconv>
#include <iostream>
#include <stdexcept>
#include <string_view>

static int port(std::string_view text)
{
    int number = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, number);
    if (result.ec != std::errc{} || result.ptr != end || number < 1 || number > 65535)
        throw std::runtime_error("端口应在 1 到 65535 之间");
    return number;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        std::cerr << "Usage: socatCmdGenerator <serverDomain> <serverIPV6Port> <serverIPV4Port>\n";
        return 1;
    }
    try {
        const auto port6 = port(argv[2]);
        const auto port4 = port(argv[3]);
        const auto server = l4d::resolveIPv6(argv[1]);
        const auto addresses = l4d::localAddresses(AF_INET);
        if (addresses.empty())
            throw std::runtime_error("找不到本地 IPv4 地址");
        for (const auto &address : addresses) {
            // Quote the IPv6 endpoint so zsh treats brackets literally.
            std::cout << "socat 'UDP6-LISTEN:" << port6 << ",bind=[" << server
                      << "],reuseaddr,fork' UDP4:" << address << ':' << port4 << '\n';
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
