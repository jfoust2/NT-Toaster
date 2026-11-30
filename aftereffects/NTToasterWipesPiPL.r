#include "AEConfig.h"
#include "AE_EffectVers.h"

#ifndef AE_OS_WIN
	#include "AE_General.r"
#endif

resource 'PiPL' (16000) {
	{
		Kind { AEEffect },
		Name { "NT-Toaster Wipes" },
		Category { "NT-Toaster" },
#ifdef AE_OS_WIN
    #if defined(AE_PROC_INTELx64)
		CodeWin64X86 {"EffectMain"},
    #elif defined(AE_PROC_ARM64)
		CodeWinARM64 {"EffectMain"},
    #endif
#elif defined(AE_OS_MAC)
		CodeMacIntel64 {"EffectMain"},
		CodeMacARM64 {"EffectMain"},
#endif
		AE_PiPL_Version { 2, 0 },
		AE_Effect_Spec_Version { PF_PLUG_IN_VERSION, PF_PLUG_IN_SUBVERS },
		AE_Effect_Version { 67073 /* 0.2.0 release, build 1: PF_VERSION(0, 2, 0, PF_Stage_RELEASE, 1) */ },
		AE_Effect_Info_Flags { 0 },
		AE_Effect_Global_OutFlags { 33554436 /* DEEP_COLOR_AWARE | NON_PARAM_VARY */ },
		AE_Effect_Global_OutFlags_2 { 0x8000000 /* SUPPORTS_THREADED_RENDERING */ },
		AE_Effect_Match_Name { "NTTO Toaster 2.0 Wipes" },
		AE_Reserved_Info { 0 },
		AE_Effect_Support_URL { "https://github.com/jfoust2/NT-Toaster" }
	}
};
