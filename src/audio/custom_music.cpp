#include "audio/custom_music.h"
#include "platform/file.h"
#include "platform/host.h"
#ifdef _WIN32
#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include "platform/com_ptr.h"
#else
#include <SDL3/SDL.h>
#include <charconv>
#include <codecvt>
#include <locale>
#include <chrono>
#endif
#include <algorithm>
#include <array>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <format>
#include <limits>
#include <vector>

namespace b2 {
namespace {
#ifdef _WIN32
using Microsoft::WRL::ComPtr;
#endif
constexpr std::string_view cache_marker="Burnout 2 custom music cache v1\n";
#ifdef _WIN32
void checked(HRESULT result,std::string_view operation) {
    if(FAILED(result)) throw std::runtime_error(std::format("{} failed (0x{:08X})",operation,static_cast<unsigned>(result)));
}
struct Media {
    std::array<HMODULE,3> modules{};
    Media() {
        // Delay loading keeps ordinary gameplay available on Windows editions
        // without Media Foundation. Only importing music needs these services.
        constexpr std::array names{L"mfplat.dll",L"mfreadwrite.dll",L"mf.dll"};
        for(unsigned i=0;i<names.size();++i) {
            modules[i]=LoadLibraryExW(names[i],nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            if(!modules[i]) {
                for(auto module:modules) if(module) FreeLibrary(module);
                throw std::runtime_error("Windows Media Foundation is unavailable. Install the Media Feature Pack to import music.");
            }
        }
        const auto initialized=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        if(FAILED(initialized)) {for(auto module:modules) FreeLibrary(module);checked(initialized,"Music import initialization");}
        try {checked(MFStartup(MF_VERSION,MFSTARTUP_FULL),"Windows media initialization");}
        catch(...) {CoUninitialize();for(auto module:modules) FreeLibrary(module);throw;}
    }
    ~Media() {MFShutdown();CoUninitialize();for(auto module:modules) FreeLibrary(module);}
};
#else
struct Media {};
#endif
bool music_file(const std::filesystem::path& path) {
    auto extension=path_text(path.extension());
    std::ranges::transform(extension,extension.begin(),[](unsigned char value){return char(std::tolower(value));});
    return extension==".mp3" || extension==".wav" || extension==".wma" || extension==".flac" ||
        extension==".m4a" || extension==".aac";
}
std::filesystem::path safe_directory(const std::filesystem::path& path) {
    const auto absolute=std::filesystem::absolute(path).lexically_normal();
    if(crosses_link(absolute)) throw std::runtime_error("Music cache must not cross a link or junction.");
    return absolute;
}
bool owned_cache(const std::filesystem::path& directory) {
    std::ifstream file(directory/"cache.txt",std::ios::binary);
    std::string marker(cache_marker.size(),'\0');file.read(marker.data(),marker.size());
    return file && marker==cache_marker;
}
void remove_cache(const std::filesystem::path& directory,const std::filesystem::path& parent) {
    if(safe_directory(directory).parent_path()!=parent || !owned_cache(directory))
        throw std::runtime_error("Refusing to remove an unrecognized music cache.");
    for(const auto& entry:std::filesystem::recursive_directory_iterator(directory)) {
        if(std::filesystem::is_symlink(entry.symlink_status()))
            throw std::runtime_error("Music cache contains a link or junction.");
    }
    std::filesystem::remove_all(directory);
}
#ifdef _WIN32
ComPtr<IMFMediaType> wma_type() {
    ComPtr<IMFCollection> types;
    checked(MFTranscodeGetAudioOutputAvailableTypes(MFAudioFormat_WMAudioV8,MFT_ENUM_FLAG_ALL,nullptr,&types),"Finding the Xbox-compatible WMA encoder");
    DWORD count=0;checked(types->GetElementCount(&count),"Reading WMA formats");
    ComPtr<IMFMediaType> selected;UINT32 smallest_block=UINT32_MAX;
    for(DWORD i=0;i<count;++i) {
        ComPtr<IUnknown> object;ComPtr<IMFMediaType> type;
        checked(types->GetElement(i,&object),"Reading a WMA format");checked(object.As(&type),"Reading WMA media type");
        UINT32 rate=0,channels=0,bytes=0,block=0;
        type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,&rate);
        type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS,&channels);
        type->GetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,&bytes);
        type->GetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,&block);
        if(rate==44100 && channels==2 && block && (std::uint64_t(bytes)*8+500)/1000==128) {
            // Windows reports several layouts for nominal 128 kbps. Prefer
            // the shorter legacy blocks: the original Xbox reader truncates
            // the larger-block layout at an input-buffer boundary.
            if(block<smallest_block) {smallest_block=block;selected=type;}
        }
    }
    if(selected) return selected;
    throw std::runtime_error("Windows has no compatible 128 kbps, 44.1 kHz stereo WMA encoder.");
}
unsigned convert(const std::filesystem::path& source,const std::filesystem::path& destination,
    const std::function<bool()>& keep_running) {
    ComPtr<IMFSourceReader> reader;
    checked(MFCreateSourceReaderFromURL(source.c_str(),nullptr,&reader),"Opening "+utf8(source.filename().wstring()));
    checked(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,FALSE),"Selecting music streams");
    checked(reader->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM,TRUE),"Selecting the audio stream");
    ComPtr<IMFMediaType> pcm;checked(MFCreateMediaType(&pcm),"Creating the PCM format");
    checked(pcm->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio),"Setting audio type");
    checked(pcm->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM),"Setting PCM type");
    checked(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,nullptr,pcm.Get()),"Decoding music to PCM");
    pcm.Reset();checked(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,&pcm),"Reading the decoded audio format");
    UINT32 rate=0,alignment=0;
    checked(pcm->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,&rate),"Reading the source sample rate");
    checked(pcm->GetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,&alignment),"Reading the source audio alignment");
    if(!rate || !alignment) throw std::runtime_error("Music decoder returned an invalid audio format.");
    ComPtr<IMFSinkWriter> writer;
    checked(MFCreateSinkWriterFromURL(destination.c_str(),nullptr,nullptr,&writer),"Creating the imported WMA file");
    const auto output=wma_type();DWORD stream=0;
    checked(writer->AddStream(output.Get(),&stream),"Selecting WMA output");
    checked(writer->SetInputMediaType(stream,pcm.Get(),nullptr),"Connecting the music converter");
    checked(writer->BeginWriting(),"Starting music conversion");
    std::uint64_t frames=0;
    while(true) {
        if(!keep_running()) throw std::runtime_error("Music import cancelled.");
        DWORD flags=0;LONGLONG timestamp=0;ComPtr<IMFSample> sample;
        checked(reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM,0,nullptr,&flags,&timestamp,&sample),"Reading music");
        if(flags&(MF_SOURCE_READERF_ERROR|MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) throw std::runtime_error("Music changed format while importing.");
        if(sample) {
            DWORD bytes=0;checked(sample->GetTotalLength(&bytes),"Reading the music packet length");
            if(bytes>1024*1024 || bytes%alignment) throw std::runtime_error("Music decoder returned an invalid PCM packet.");
            checked(sample->SetSampleTime(static_cast<LONGLONG>(frames*10000000/rate)),"Setting music packet time");
            checked(sample->SetSampleDuration(static_cast<LONGLONG>((frames+bytes/alignment)*10000000/rate-frames*10000000/rate)),"Setting music packet duration");
            frames+=bytes/alignment;
            if(frames/rate>UINT32_MAX/1000) throw std::runtime_error("Music exceeds the Xbox soundtrack duration limit.");
            checked(writer->WriteSample(stream,sample.Get()),"Encoding music");
        }
        if(flags&MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    if(!frames) throw std::runtime_error("Music file contains no audio.");
    checked(writer->Finalize(),"Finishing the imported WMA file");
    return static_cast<unsigned>((frames*1000+rate-1)/rate);
}
#else
unsigned convert(const std::filesystem::path& source,const std::filesystem::path& destination,
    const std::function<bool()>& keep_running) {
    const auto input=path_text(source),output=path_text(destination);
    const char* arguments[]={"ffmpeg","-v","error","-nostdin","-n","-i",input.c_str(),"-map","0:a:0","-vn","-ar","44100","-ac","2","-c:a","wmav2","-b:a","128k",output.c_str(),nullptr};
    std::unique_ptr<SDL_Process,decltype(&SDL_DestroyProcess)> process(SDL_CreateProcess(arguments,false),SDL_DestroyProcess);
    if(!process) throw std::runtime_error(std::string("Music import requires FFmpeg on PATH: ")+SDL_GetError());
    int code=0;
    while(!SDL_WaitProcess(process.get(),false,&code)) {
        if(!keep_running()) {SDL_KillProcess(process.get(),true);SDL_WaitProcess(process.get(),true,&code);throw std::runtime_error("Music import cancelled.");}
        SDL_Delay(20);
    }
    if(code) throw std::runtime_error("FFmpeg could not convert "+input+"; see its error output.");
    // Read ASF File Properties from the actual encoded output. This is also
    // the duration the original Xbox WMA reader sees, excluding preroll.
    File file(destination);const auto header=file.read(0,30);const auto objects=u32(header,24);
    if(objects>128) throw std::runtime_error("Imported WMA header exceeds its object limit.");
    std::uint64_t offset=30;
    constexpr std::array<unsigned char,16> properties{0xA1,0xDC,0xAB,0x8C,0x47,0xA9,0xCF,0x11,0x8E,0xE4,0x00,0xC0,0x0C,0x20,0x53,0x65};
    for(unsigned i=0;i<objects;++i) {
        const auto object=file.read(offset,24);std::uint64_t size;std::memcpy(&size,object.data()+16,8);
        if(size<24) throw std::runtime_error("Invalid imported WMA object.");file.check(offset,size);
        if(!std::memcmp(object.data(),properties.data(),16)) {
            if(size<104) throw std::runtime_error("Truncated imported WMA properties.");
            const auto data=file.read(offset,104);std::uint64_t duration,preroll;
            std::memcpy(&duration,data.data()+64,8);std::memcpy(&preroll,data.data()+80,8);
            const auto milliseconds=duration/10000;
            if(milliseconds<=preroll || milliseconds-preroll>UINT32_MAX) throw std::runtime_error("Invalid imported music duration.");
            return static_cast<unsigned>(milliseconds-preroll);
        }
        offset+=size;
    }
    throw std::runtime_error("Imported WMA lacks its ASF duration.");
}
#endif
void name(std::vector<std::byte>& database,std::size_t offset,const std::wstring& source) {
    // ST.DB stores UTF-16LE even when the host uses 32-bit wchar_t.
#ifdef _WIN32
    const std::u16string text(reinterpret_cast<const char16_t*>(source.data()),source.size());
#else
    const auto text=std::wstring_convert<std::codecvt_utf8_utf16<char16_t>,char16_t>{}.from_bytes(utf8(source));
#endif
    auto count=std::min<std::size_t>(text.size(),31);
    if(count && text[count-1]>=0xD800 && text[count-1]<=0xDBFF) --count;
    std::memcpy(database.data()+offset,text.data(),count*sizeof(char16_t));
}
}
unsigned custom_music_count(const std::filesystem::path& directory) {
    if(!owned_cache(directory)) return 0;
    std::ifstream file(directory/"ST.DB",std::ios::binary);
    std::array<std::byte,512> header{},record{};
    file.read(reinterpret_cast<char*>(header.data()),header.size());
    const auto lists=u32(header,4);
    if(!file || u32(header,0)!=1 || !lists || lists>max_soundtracks) return 0;
    unsigned total=0;
    for(unsigned i=0;i<lists;++i) {
        file.read(reinterpret_cast<char*>(record.data()),record.size());
        const auto count=u32(record,8);
        if(!file || u32(record,0)!=0x21371 || u32(record,4)!=u32(header,12+i*4) || !count || count>songs_per_soundtrack) return 0;
        total+=count;
    }
    return total;
}
unsigned import_custom_music(const std::filesystem::path& source,const std::filesystem::path& destination,
    const std::function<bool(unsigned,unsigned,std::string_view)>& progress) {
    const auto input=std::filesystem::canonical(source),output=safe_directory(destination),parent=output.parent_path();
    if(!std::filesystem::is_directory(input)) throw std::runtime_error("Choose a folder containing music files.");
    for(auto cursor=input;!cursor.empty();cursor=cursor.parent_path()) {
        if(cursor==output) throw std::runtime_error("Choose your original music folder, not the imported cache.");
        if(cursor==cursor.parent_path()) break;
    }
    std::vector<std::filesystem::path> files;
    for(const auto& entry:std::filesystem::directory_iterator(input)) {
        if(entry.is_regular_file() && music_file(entry.path())) {
            if(files.size()==max_soundtracks*songs_per_soundtrack)
                throw std::runtime_error("The Xbox music catalogue is full (100 soundtracks of 500 songs).");
            files.push_back(entry.path());
        }
    }
    if(files.empty()) throw std::runtime_error("No supported music found. Choose MP3, WAV, WMA, FLAC, M4A or AAC files.");
    std::ranges::sort(files);
    if(std::filesystem::exists(output) && !owned_cache(output)) throw std::runtime_error("The music cache contains unrecognized files; choose another cache directory.");
    std::filesystem::create_directories(parent);
    std::array<std::byte,16> id{};random_bytes(id.data(),id.size());const auto suffix=hex_bytes(id);
    const auto temporary=parent/utf8_path(path_text(output.filename())+"-import-"+suffix);
    const auto previous=parent/utf8_path(path_text(output.filename())+"-previous-"+suffix);
    if(std::filesystem::exists(temporary) || std::filesystem::exists(previous)) throw std::runtime_error("Music import directory already exists.");
    std::filesystem::create_directory(temporary);write_text(temporary/"cache.txt",cache_marker,false);
    try {
        Media media;
        const auto count=static_cast<unsigned>(files.size());
        const auto lists=(count+songs_per_soundtrack-1)/songs_per_soundtrack;
        constexpr unsigned groups_per_list=(songs_per_soundtrack+5)/6;
        const auto groups=(lists-1)*groups_per_list+((count-1)%songs_per_soundtrack)/6+1;
        std::vector<std::byte> database(0xCA00+groups*512);
        const auto put=[&](std::size_t offset,std::uint32_t value){std::memcpy(database.data()+offset,&value,4);};
        put(0,1);put(4,lists);put(8,lists+1);
        auto collection=wide(path_text(input.filename()));
        if(collection.empty()) collection=L"Custom music";
        std::uint64_t total_time=0;
        for(unsigned i=0;i<count;++i) {
            const auto title=path_text(files[i].filename());
            const auto keep_running=[&]{return !progress || progress(i,count,title);};
            if(!keep_running()) throw std::runtime_error("Music import cancelled.");
            const auto list=i/songs_per_soundtrack,index=i%songs_per_soundtrack,base=(list+1)*512;
            if(!index) {
                put(12+list*4,list+1);
                put(base,0x21371);put(base+4,list+1);put(base+8,std::min(count-i,songs_per_soundtrack));
                name(database,base+352,lists==1?collection:std::format(L"{} - {}",list+1,collection));
                total_time=0;
            }
            // E0E85 indexes the soundtrack's local group table. E0E92 uses
            // the global record number. A partial group cannot span lists.
            const auto group=list*groups_per_list+index/6,slot=index%6,song=((group+1)<<16)|slot;
            const auto folder=temporary/std::format("{:04x}",group+1);std::filesystem::create_directories(folder);
            const auto duration=convert(files[i],folder/std::format("{:08x}.WMA",song),keep_running);
            const auto record=0xCA00+group*512;
            if(!slot) {
                put(base+12+index/6*4,group);put(record,0x31073);put(record+4,list+1);put(record+8,index/6);
            }
            put(record+16+slot*4,song);put(record+40+slot*4,duration);
            name(database,record+64+slot*64,wide(path_text(files[i].stem())));total_time+=duration;
            if(total_time>UINT32_MAX) throw std::runtime_error("Custom soundtrack total duration exceeds the Xbox limit.");
            put(base+348,static_cast<unsigned>(total_time));
            if(i+1==count) put(412,slot==5?(group+2)<<16:song+1);
        }
        write_text(temporary/"ST.DB",std::string_view(reinterpret_cast<const char*>(database.data()),database.size()),false);
        if(progress && !progress(count,count,{})) throw std::runtime_error("Music import cancelled.");
        if(safe_directory(temporary).parent_path()!=parent || safe_directory(previous).parent_path()!=parent)
            throw std::runtime_error("Music import paths left their cache directory.");
        const bool existed=std::filesystem::exists(output);
        if(existed) std::filesystem::rename(output,previous);
        try {std::filesystem::rename(temporary,output);}
        catch(...) {if(existed) std::filesystem::rename(previous,output);throw;}
        if(existed) remove_cache(previous,parent);
        return count;
    } catch(...) {
        if(std::filesystem::exists(temporary)) remove_cache(temporary,parent);
        throw;
    }
}
MusicImport::~MusicImport() {cancel();if(worker_.joinable()) worker_.join();}
void MusicImport::start(const std::filesystem::path& source,const std::filesystem::path& destination) {
    cancel();if(worker_.joinable()) worker_.join();
    cancelled_.store(false,std::memory_order_relaxed);
    {std::lock_guard lock(mutex_);progress_={};}
    worker_=std::thread([this,source,destination] {
        try {
            const auto count=import_custom_music(source,destination,[&](unsigned completed,unsigned total,std::string_view file) {
                if(cancelled_.load(std::memory_order_relaxed)) return false;
                std::lock_guard lock(mutex_);progress_.completed=completed;progress_.total=total;
                if(progress_.file!=file) progress_.file=file;return true;
            });
            std::lock_guard lock(mutex_);progress_.completed=progress_.total=count;progress_.succeeded=true;
            progress_.message=std::format("Imported {} songs. Choose a soundtrack in the game's Music Selection menu.",count);progress_.finished=true;
        } catch(const std::exception& error) {
            std::lock_guard lock(mutex_);progress_.message=error.what();progress_.finished=true;
        }
    });
}
void MusicImport::cancel() {cancelled_.store(true,std::memory_order_relaxed);}
MusicImportProgress MusicImport::status() const {std::lock_guard lock(mutex_);return progress_;}
}
