// Development client only. Authenticate normally against the dedicated local stack.
#include <windows.h>
#include <cstdio>
#include <LUCurate/Main.h>
#include <LUCurate/Linker.h>
#include <LwoNetClient/LwoNetClient.h>
#include <LWOInterface/InterfaceMessages.h>
#include <LWOInterface/LWOInterfaceManager.h>
#include <LWOUi/LWOUIInterface.h>
#include <LWOUi/NDUIBaseScene.h>

static wchar_t statusPath[MAX_PATH];
static bool selecting = false;

static void report(const char* state) {
    FILE* f = nullptr;
    if (!_wfopen_s(&f,statusPath,L"a")) {
        fprintf(f,"%s\n",state);
        fclose(f);
    }
}

struct Login : LwoNetClient {
    bool initialize(int kind, bool reload) {
        bool ok = LC_CALL_ORIGINAL_FUNCTION("LwoNetClient::InitializeNetwork",
            bool(__thiscall*)(LwoNetClient*,int,bool),this,kind,reload);
        if (!ok || reload) return ok;
        wchar_t secret[64]{};
        auto n = GetEnvironmentVariableW(L"LU_BAKER_LOGIN",secret,64);
        if (!n || n>=64) return ok;
        SetEnvironmentVariableW(L"LU_BAKER_LOGIN",nullptr);
        selecting = true;
        report("connecting");
        bool sent = ConnectToAuthServer(L"127.0.0.1",L"probebaker",secret,0ULL)!=nullptr;
        SecureZeroMemory(secret,sizeof secret);
        if (!sent) report("connection failed");
        return sent;
    }

    void characters(unsigned char* packet,unsigned length,unsigned net) {
        if (!selecting) {
            LC_CALL_ORIGINAL_FUNCTION("LwoNetClient::Process_World_CharacterListResponse",
                void(__thiscall*)(LwoNetClient*,void*,unsigned,unsigned),this,packet,length,net);
            return;
        }
        selecting = false;
        constexpr unsigned long long expected = (1ULL<<60) | 900001;
        // Single record only. No assumptions about the size of equipped item lists.
        for (unsigned offset : {7u,8u}) {
            if (!packet || length < offset+10 || packet[offset]!=1 || packet[offset+1]!=0) continue;
            unsigned long long id;
            memcpy(&id,packet+offset+2,sizeof id);
            if (id!=expected) continue;
            LoadConfigFilesMsg profile;
            profile.profileName = L"ProbeBaker";
            SEND_CFG_MSG(profile);
            report("selecting character");
            // The list carries the world object bit. LoginCharacter expects the database ID.
            LoginCharacter(id & ~(1ULL<<60));
            return;
        }
        report("unexpected character list");
    }
};

struct Startup : LWOUIInterface {
    bool start() {
        bool ok = LC_CALL_ORIGINAL_FUNCTION("LWOUIInterface::Startup",bool(__thiscall*)(LWOUIInterface*),this);
        if (ok && GetUIManager()) {
            auto& scenes = GetUIManager()->m_listSceneChange;
            scenes.clear();
            scenes.push_back("GenericPopup");
        }
        return ok;
    }
};

BOOL WINAPI DllMain(HMODULE, DWORD reason, LPVOID) {
    if (reason==DLL_PROCESS_ATTACH) {
        lc_modinfo info(L"ProbeTravel",L"LU Graphics");
        lucurate_register_mod(&info);
    }
    return TRUE;
}

// The SDK AuthPortChanger's two port constants for Wonderland 1.10.64.
// Keep the default Wonderland stack running on 1001, even during a bake.
#include <Tools/Ghidra.h>
static bool localPort() {
    for (auto address : {0x00b2e442u,0x00b2e3b6u}) {
        auto site = RelocateAddressFromGhidra<void*>(address);
        DWORD old, value;
        memcpy(&value,site,sizeof value);
        if (value!=1001 || !VirtualProtect(site,sizeof value,PAGE_READWRITE,&old)) return false;
        value = GetEnvironmentVariableW(L"LU_BAKER_PRIVATE",nullptr,0) ? 31001 : 21001;
        memcpy(site,&value,sizeof value);
        if (!VirtualProtect(site,sizeof value,old,&old)) return false;
        FlushInstructionCache(GetCurrentProcess(),site,sizeof value);
    }
    return true;
}

void __stdcall ModMain() {
    auto n = GetEnvironmentVariableW(L"LU_BAKER_RUN",statusPath,MAX_PATH);
    if (!n || n>=MAX_PATH-16 || !GetEnvironmentVariableW(L"LU_BAKER_LOGIN",nullptr,0)) return;
    wcscat_s(statusPath,L"\\login.txt");
    report("loaded");
    if (!localPort()) { report("unsupported client"); return; }
    Lucurate::request_replace_function("LwoNetClient::InitializeNetwork",&Login::initialize);
    Lucurate::request_replace_function("LwoNetClient::Process_World_CharacterListResponse",&Login::characters);
    Lucurate::request_vftable_patch("LWOUIInterface::vftable",5,&Startup::start);
}
