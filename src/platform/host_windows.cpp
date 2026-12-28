#include <winsock2.h>
#include <ws2tcpip.h>
#include "platform/host.h"
#include <bcrypt.h>
#include <iphlpapi.h>
#include <array>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <intrin.h>
#include <format>
#include <climits>
namespace b2 {
bool file_metadata(const std::filesystem::path& path,FileMetadata& output,HANDLE file) {
    const bool by_name=file==INVALID_HANDLE_VALUE;
    if(by_name) {
        file=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file==INVALID_HANDLE_VALUE) return false;
    }
    FILE_BASIC_INFO info{};LARGE_INTEGER size{};
    const bool ok=GetFileInformationByHandleEx(file,FileBasicInfo,&info,sizeof(info)) &&
        ((info.FileAttributes&FILE_ATTRIBUTE_DIRECTORY) || GetFileSizeEx(file,&size));
    if(by_name) {
        const auto error=GetLastError();CloseHandle(file);if(!ok) SetLastError(error);
    }
    if(!ok) return false;
    output={std::uint64_t(info.CreationTime.QuadPart),std::uint64_t(info.LastAccessTime.QuadPart),
        std::uint64_t(info.LastWriteTime.QuadPart),std::uint64_t(info.ChangeTime.QuadPart),std::uint64_t(size.QuadPart),info.FileAttributes};
    return true;
}
bool file_id(HANDLE file,std::uint64_t& id) {
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(file,&info)) return false;
    id=(std::uint64_t(info.nFileIndexHigh)<<32)|info.nFileIndexLow;return true;
}
std::string cpu_name() {
    std::array<char,49> brand{};int info[4];__cpuid(info,0x80000000);
    if(unsigned(info[0])>=0x80000004) for(unsigned i=0;i<3;++i) {__cpuid(info,0x80000002+i);std::memcpy(brand.data()+i*16,info,16);}
    return brand[0]?brand.data():"Unknown x64 CPU";
}
std::string build_description() {
    const auto* module=reinterpret_cast<const std::byte*>(GetModuleHandleW(nullptr));
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
    const auto* image=reinterpret_cast<const IMAGE_NT_HEADERS64*>(module+dos->e_lfanew);
    return std::format("PE {:08X}, image {} bytes",image->FileHeader.TimeDateStamp,image->OptionalHeader.SizeOfImage);
}
std::filesystem::path executable_path() {
    std::array<wchar_t,32768> path{};const auto size=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if(!size || size==path.size()) throw std::runtime_error("Cannot locate executable");return std::wstring_view(path.data(),size);
}
std::filesystem::path data_root() {
    // The launch path can differ in letter case or pass through a junction or mapped drive.
    const auto folder=executable_path().parent_path();
    std::error_code error;auto resolved=std::filesystem::canonical(folder,error);
    return error || resolved.native().starts_with(L"\\\\?\\")?folder:resolved;
}
std::filesystem::path resource_path(std::string_view name) {return executable_path().parent_path()/"resources"/name;}
void random_bytes(void* output,std::size_t size) {
    if(size>ULONG_MAX || BCryptGenRandom(nullptr,static_cast<PUCHAR>(output),static_cast<ULONG>(size),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)
        throw std::runtime_error("Native random source failed");
}
std::uint32_t ethernet_status() {
    MIB_IF_TABLE2* table=nullptr;
    if(GetIfTable2(&table)!=NO_ERROR) throw std::runtime_error("Native Ethernet status query failed");
    std::unique_ptr<MIB_IF_TABLE2,decltype(&FreeMibTable)> interfaces(table,FreeMibTable);
    for(unsigned i=0;i<table->NumEntries;++i) {
        const auto& link=table->Table[i];
        if(link.Type!=IF_TYPE_ETHERNET_CSMACD || !link.InterfaceAndOperStatusFlags.HardwareInterface ||
           link.OperStatus!=IfOperStatusUp || link.MediaConnectState!=MediaConnectStateConnected) continue;
        const auto speed=std::min(link.TransmitLinkSpeed,link.ReceiveLinkSpeed);
        return 1|(speed>=100000000?2U:speed>=10000000?4U:0U);
    }
    return 0;
}
std::uint32_t dos_error(std::uint32_t status) {
    using Convert=ULONG(WINAPI*)(LONG);
    static const auto convert=reinterpret_cast<Convert>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlNtStatusToDosError"));
    if(!convert) throw std::runtime_error("Native NTSTATUS conversion is unavailable");return convert(static_cast<LONG>(status));
}
}
