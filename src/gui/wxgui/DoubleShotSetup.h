// Private Windows Double Shot setup; keeps the existing GamePad stream as the sole host.
#pragma once
#include "Common/socket.h"
#include <bcrypt.h>
#include <iphlpapi.h>
#include <wincrypt.h>
#include <fstream>
#include "../../../externals/double-shot/private-source/LocalHostPolicy.h"
#include "../../../externals/double-shot/private-source/PrivateGamePadHost.h"
#include <wx/msgdlg.h>
#include <commctrl.h>
#include "input/InputManager.h"
#include "Cafe/HW/Latte/Core/PrivateDrcCapture.h"
#include "Cafe/OS/libs/coreinit/HomeSession.h"
#include "../../../externals/double-shot/private-source/LinkMic.h"

namespace DoubleShotSetup {
using doubleshot::desktop::CemuDevice;
inline void ClearHost() noexcept {
    PrivateDrcCapture::StopLive();
    doubleshot::desktop::UnregisterApplication(0);
    doubleshot::desktop::CemuSession=CemuDevice::Off;
    gamepad::link_mic::PhysicalMode=false;
    for(const auto* name:{L"CEMUX_OFFLINE_DRC_FRAMES",L"CEMUX_OFFLINE_DRC_WARMUP_MS",
            L"CEMUX_OFFLINE_DRC_BIDI",L"CEMUX_ALLY_CODE",L"CEMUX_ALLY_BIND",
            L"CEMUX_OFFLINE_DRC_LIVE",L"CEMUX_DOUBLE_SHOT_GAMEPAD",L"CEMUX_DOUBLE_SHOT_HOST"})
        _wputenv_s(name,L"");
}
inline void TurnOff() {
    doubleshot::desktop::SaveCemuDevice(CemuDevice::Off);
    ClearHost();
}

inline wxArrayString PrivateAddresses()
{
	std::vector<IP_ADAPTER_ADDRESSES> buffer(64);
	ULONG bytes=static_cast<ULONG>(buffer.size()*sizeof(buffer.front()));
	constexpr ULONG flags=GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER|GAA_FLAG_INCLUDE_GATEWAYS;
	auto status=GetAdaptersAddresses(AF_INET,flags,nullptr,buffer.data(),&bytes);
	if(status==ERROR_BUFFER_OVERFLOW)
	{
		buffer.resize((bytes+sizeof(buffer.front())-1)/sizeof(buffer.front()));
		status=GetAdaptersAddresses(AF_INET,flags,nullptr,buffer.data(),&bytes);
	}
	wxArrayString addresses;
	if(status!=NO_ERROR) return addresses;
	for(auto* nick=buffer.data(); nick; nick=nick->Next)
	{
		if(nick->OperStatus!=IfOperStatusUp) continue;
		for(auto* entry=nick->FirstUnicastAddress; entry; entry=entry->Next)
		{
			const auto* socket=entry->Address.lpSockaddr;
			if(!socket || socket->sa_family!=AF_INET) continue;
			const auto ip=ntohl(reinterpret_cast<const sockaddr_in*>(socket)->sin_addr.S_un.S_addr);
			if((ip>>24)!=10 && (ip>>20)!=0xac1 && (ip>>16)!=0xc0a8) continue;
			const auto address=wxString::FromUTF8(fmt::format("{}.{}.{}.{}",ip>>24,(ip>>16)&255,(ip>>8)&255,ip&255));
			if(addresses.Index(address)==wxNOT_FOUND)
			{
				if(nick->FirstGatewayAddress) addresses.Insert(address,0);
				else addresses.Add(address);
			}
		}
	}
	return addresses;
}

inline std::string LoadOrCreateCode(const fs::path& path)
{
	if(fs::exists(path))
	{
		const auto size=fs::file_size(path);
		if(!size || size>4096) throw std::runtime_error("Invalid saved CemuX pairing file");
		std::vector<BYTE> buffer(static_cast<size_t>(size));
		std::ifstream file(path,std::ios::binary);
		if(!file.read(reinterpret_cast<char*>(buffer.data()),buffer.size()))
			throw std::runtime_error("Could not read the saved connection code");
		DATA_BLOB input{static_cast<DWORD>(buffer.size()),buffer.data()},plain{};
		if(!CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain))
			throw std::runtime_error("This Windows account could not open the saved connection code");
		std::string code(reinterpret_cast<const char*>(plain.pbData),plain.cbData);
		SecureZeroMemory(plain.pbData,plain.cbData);
		LocalFree(plain.pbData);
		if(code.size()!=32 || code.find_first_not_of("0123456789ABCDEF")!=std::string::npos)
			throw std::runtime_error("Invalid saved CemuX connection code");
		return code;
	}
	std::array<UCHAR,16> key{};
	if(BCryptGenRandom(nullptr,key.data(),static_cast<ULONG>(key.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)
		throw std::runtime_error("Could not generate a connection code");
	std::string code;
	for(auto byte:key) fmt::format_to(std::back_inserter(code),"{:02X}",byte);
	SecureZeroMemory(key.data(),key.size());
	DATA_BLOB input{static_cast<DWORD>(code.size()),reinterpret_cast<BYTE*>(code.data())},sealed{};
	if(!CryptProtectData(&input,L"Double Shot for CemuX",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&sealed))
		throw std::runtime_error("Could not protect the connection code");
	const auto temp=fs::path(path.wstring()+L".tmp");
	std::ofstream output(temp,std::ios::binary|std::ios::trunc);
	output.write(reinterpret_cast<const char*>(sealed.pbData),sealed.cbData);
	LocalFree(sealed.pbData);
	output.close();
	if(!output || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
		throw std::runtime_error("Could not save the connection code");
	return code;
}

inline void Configure(const std::string& code, const std::wstring& address)
{
	gamepad::link_mic::PhysicalMode=address==L"127.0.0.1" && doubleshot::desktop::Enabled(0);
	const auto evidence=ActiveSettings::GetUserDataPath()/"double-shot-capture";
	const auto wide_code=std::wstring(code.begin(),code.end());
	if(_wputenv_s(L"CEMUX_DOUBLE_SHOT_HOST",L"1") ||
       _wputenv_s(L"CEMUX_DOUBLE_SHOT_GAMEPAD",doubleshot::desktop::Enabled(0)?L"1":L"") ||
       _wputenv_s(L"CEMUX_OFFLINE_DRC_FRAMES",L"1400") ||
	   _wputenv_s(L"CEMUX_OFFLINE_DRC_WARMUP_MS",L"0") ||
	   _wputenv_s(L"CEMUX_OFFLINE_DRC_BIDI",L"1") ||
	   _wputenv_s(L"CEMUX_ALLY_CODE",wide_code.c_str()) ||
	   _wputenv_s(L"CEMUX_ALLY_BIND",address.c_str()) ||
	   _wputenv_s(L"CEMUX_OFFLINE_DRC_LIVE",evidence.c_str()))
		throw std::runtime_error("Could not configure the Double Shot host");
    PrivateDrcCapture::EnableLive();
}

inline void Restore()
{
	if(coreinit::NativeHomeSession::IsHelperStartup()) {
        // Native HOME and manual helpers follow only their launching host.
        if(std::getenv("CEMUX_DOUBLE_SHOT_GAMEPAD"))
            doubleshot::desktop::CemuSession=CemuDevice::GamePad;
        return;
    }
    const auto device=doubleshot::desktop::SavedCemuDevice();
    doubleshot::desktop::CemuSession=device;
    if(device==CemuDevice::Off){
        if(std::getenv("CEMUX_DOUBLE_SHOT_HOST") || std::getenv("CEMUX_DOUBLE_SHOT_GAMEPAD"))ClearHost();
        return;
    }
	const auto* inheritedBind=std::getenv("CEMUX_ALLY_BIND");
	gamepad::link_mic::PhysicalMode=doubleshot::desktop::Enabled(0) &&
		(!inheritedBind || std::string_view(inheritedBind)=="127.0.0.1");
	if(std::getenv("CEMUX_ALLY_CODE") || std::getenv("CEMUX_OFFLINE_DRC_LIVE") ||
	   std::getenv("CEMUX_OFFLINE_DRC_CAPTURE"))
	{
		// Stop Game starts a fresh Cemu process with the current stream settings.
		// Its inherited code is still valid, but the previous owner's PID/birth
		// registration expires. Advertise this process without replacing the key
		// or the explicitly configured stream/capture paths.
		try
		{
			const auto* code=std::getenv("CEMUX_ALLY_CODE");
			const auto* bind=std::getenv("CEMUX_ALLY_BIND");
			if(code && bind && std::string_view(bind)=="127.0.0.1" &&
			   doubleshot::desktop::Enabled(0) && doubleshot::desktop::ValidKey(code))
			{
				doubleshot::desktop::RegisterApplication(0);doubleshot::desktop::Publish(0,code);
				doubleshot::desktop::OpenReceiver();
				cemuLog_log(LogType::Force,"Double Shot: registered inherited physical GamePad host for this replacement process");
			}
		}
		catch(const std::exception& error)
		{
			cemuLog_log(LogType::Force,"Double Shot: could not register inherited GamePad host: {}",error.what());
		}
		return;
	}
	try
	{
		const auto path=doubleshot::desktop::CemuCodePath();
		if(device==CemuDevice::GamePad)doubleshot::desktop::SetMode(0,true);
		// Keep the saved identity across launches, including changes of LAN address.
		const auto* bind=_wgetenv(L"CEMUX_ALLY_BIND");
		std::wstring address;
        if(bind && *bind) address=bind;
        else if(device==CemuDevice::GamePad) address=L"127.0.0.1";
		else
		{
			const auto addresses=PrivateAddresses();
			if(addresses.empty()) throw std::runtime_error("No private LAN address is available for Double Shot");
			address=addresses[0].ToStdWstring();
		}
		const auto code=LoadOrCreateCode(path);
        Configure(code,address);
        if(doubleshot::desktop::Enabled(0)){
            doubleshot::desktop::RegisterApplication(0);doubleshot::desktop::Publish(0,code);
            if(!doubleshot::desktop::OpenReceiver())throw std::runtime_error("GamePad receiver unavailable");
        }
		cemuLog_log(LogType::Force,"Double Shot: restored saved host setup; stream starts with the game");
	}
	catch(const std::exception& error)
	{
		ClearHost();
        cemuLog_log(LogType::Force,"Double Shot: could not restore host setup: {}",error.what());
	}
}

inline void OpenHandheld(wxWindow* owner)
{
	const auto addresses=PrivateAddresses();
    if(addresses.empty()){
        wxMessageBox("No private LAN address is available. Connect this PC and the handheld to the same network.","Double Shot",wxOK|wxICON_INFORMATION,owner);return;
    }
    const bool local=false;
    const wxString address=addresses[0];
	try
	{
		const auto data=ActiveSettings::GetUserDataPath();
		const auto code=LoadOrCreateCode(doubleshot::desktop::CemuCodePath());
		doubleshot::desktop::SaveCemuDevice(CemuDevice::Handheld);
        doubleshot::desktop::UnregisterApplication(0);
        Configure(code,address.ToStdWstring());
        const auto mode=doubleshot::local_host::Setting(local);
        std::ofstream transport(data/"double-shot-transport.txt",std::ios::binary|std::ios::trunc);
        transport.write(mode.data(),mode.size());transport.close();
        if(!transport)throw std::runtime_error("Host configured, but its local/LAN preference could not be saved");
		wxMessageDialog details(owner,
            "Host IP: "+address+"\nCode: "+wxString::FromUTF8(code),
			"Double Shot for CemuX",wxOK|wxICON_INFORMATION);
		details.ShowModal();
	}
	catch(const std::exception& error)
	{
		wxMessageBox(wxString::FromUTF8(error.what()),"Double Shot",wxOK|wxICON_WARNING,owner);
	}
}
inline void PairGamePad(wxWindow* owner)
{
    try{
        if(CafeSystem::IsTitleRunning()){
            if(!doubleshot::desktop::Enabled(0)){
                wxMessageBox("Stop the game before switching from Handheld PC to Wii U GamePad mode.","Double Shot",wxOK|wxICON_INFORMATION,owner);return;
            }
        }else{
            doubleshot::desktop::SetMode(0,true);
            doubleshot::desktop::CemuSession=CemuDevice::GamePad;
            const auto code=LoadOrCreateCode(doubleshot::desktop::CemuCodePath());
            Configure(code,L"127.0.0.1");
            const auto mode=doubleshot::local_host::Setting(true);
            std::ofstream transport(ActiveSettings::GetUserDataPath()/"double-shot-transport.txt",std::ios::binary|std::ios::trunc);
            transport.write(mode.data(),mode.size());transport.close();
            if(!transport)throw std::runtime_error("Could not save the GamePad connection setting");
            doubleshot::desktop::RegisterApplication(0);doubleshot::desktop::Publish(0,code);
        }
        if(!doubleshot::desktop::OpenReceiver(true))throw std::runtime_error("DoubleShot GamePad Edition was not found. Place its release folder beside the emulator folder, or run its firmware installer once.");
        if(!CafeSystem::IsTitleRunning())doubleshot::desktop::SaveCemuDevice(CemuDevice::GamePad);
    }catch(const std::exception& error){
        if(!CafeSystem::IsTitleRunning()){ClearHost();Restore();}
        wxMessageBox(wxString::FromUTF8(error.what()),"Double Shot",wxOK|wxICON_WARNING,owner);}
}
inline int ChooseDevice(wxWindow* owner, bool playing)
{
    // Native command links own their text/background colors. A wx list box
    // inherited white text while Windows kept its selection area white.
    const TASKDIALOG_BUTTON devices[]{
        {100,L"Handheld PC\nUse the existing LAN address and connection code."},
        {101,L"GamePad\nPair a physical Wii U GamePad through the C5 USB adapter."},
        {102,L"Turn off Double Shot\nUse the normal CemuX screens and controls. Keep saved pairing."}};
    TASKDIALOGCONFIG dialog{};dialog.cbSize=sizeof(dialog);
    dialog.hwndParent=owner?static_cast<HWND>(owner->GetHandle()):nullptr;
    dialog.dwFlags=TDF_USE_COMMAND_LINKS|TDF_ALLOW_DIALOG_CANCELLATION|TDF_SIZE_TO_CONTENT;
    dialog.dwCommonButtons=TDCBF_CANCEL_BUTTON;
    dialog.pszWindowTitle=L"Set up Double Shot";dialog.pszMainInstruction=L"Choose your device";
    const bool physical=doubleshot::desktop::Enabled(0);
    // A running title can release either device or re-pair its GamePad.
    const unsigned offset=playing?(physical?1u:2u):0u;
    dialog.cButtons=3-offset;dialog.pButtons=devices+offset;
    dialog.nDefaultButton=physical?101:playing?IDCANCEL:100;
    int selected=0;const auto shown=TaskDialogIndirect(&dialog,&selected,nullptr,nullptr);
    if(FAILED(shown)){
        wxMessageBox("Could not open the Double Shot device chooser.","Double Shot",wxOK|wxICON_WARNING,owner);return IDCANCEL;
    }
    return selected;
}
inline void Open(wxWindow* owner)
{
    const int selected=ChooseDevice(owner,false);
    if(selected!=100&&selected!=101&&selected!=102)return;
    try{
        if(selected==102){TurnOff();return;}
        const bool gamepad=selected==101;
        if(!gamepad){OpenHandheld(owner);return;}
        PairGamePad(owner);
    }catch(const std::exception& error){wxMessageBox(wxString::FromUTF8(error.what()),"Double Shot",wxOK|wxICON_WARNING,owner);}
}

}
