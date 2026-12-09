// Bodies for the /Script/HLSLMaterialRuntime stand-in. Clean-room; generated as logging stubs, then edited by hand.
#include "HLSLMaterialRuntimeStandin.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, HLSLMaterialRuntime)
DEFINE_LOG_CATEGORY_STATIC(LogHLSLMaterialRuntimeStandin, Log, All);

#define STANDIN_TODO(Name) { static bool bLogged = false; if (!bLogged) { bLogged = true; UE_LOG(LogHLSLMaterialRuntimeStandin, Warning, TEXT("TODO(stub) %s"), TEXT(Name)); } }
