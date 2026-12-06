#include "serial/serial_baudrate_linux.hpp"

#include <stdexcept>
#include <string>

#ifdef __linux__
#include <asm/termbits.h>
#include <sys/ioctl.h>
#endif

namespace spacestation::serial
{
void SetLinuxCustomBaudRate(int fd, int baud_rate)
{
#if defined(__linux__) && defined(TCGETS2) && defined(TCSETS2) && defined(BOTHER)
    struct termios2 tio{};
    if (ioctl(fd, TCGETS2, &tio) != 0) throw std::runtime_error("读取自定义波特率配置失败。");
    tio.c_cflag &= ~CBAUD;
    tio.c_cflag |= BOTHER;
    tio.c_ispeed = static_cast<unsigned int>(baud_rate);
    tio.c_ospeed = static_cast<unsigned int>(baud_rate);
    if (ioctl(fd, TCSETS2, &tio) != 0)
        throw std::runtime_error("当前串口驱动不支持该波特率：" + std::to_string(baud_rate));
#else
    (void)fd;
    throw std::runtime_error("当前系统不支持该波特率：" + std::to_string(baud_rate));
#endif
}
}  // namespace spacestation::serial
