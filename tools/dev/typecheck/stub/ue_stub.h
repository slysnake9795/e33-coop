#pragma once
#include <cstdint>
#include <string>
#include <functional>
#include <utility>
#include <vector>
#define STR(x) L##x
namespace RC::Unreal {
using int32=int32_t; using uint8=uint8_t; using int64=int64_t;
struct UObject; struct UFunction; struct UClass; struct UStruct; struct FProperty; struct FFrame; struct FName{}; struct FField;
struct FProperty { template<class T> T* ContainerPtrToValuePtr(void*); int32 GetSize(); int32 GetOffset_Internal(); FProperty* GetPropertyLinkNext(); };
struct FScriptArray { void* GetData(); int32 Num(); };
struct UObject { UClass* GetClassPrivate(); UFunction* GetFunctionByNameInChain(const wchar_t*); void ProcessEvent(UFunction*,void*); std::wstring GetName(); std::wstring GetFullName(); UObject* GetOuterPrivate(); };
struct UStruct:UObject{ UStruct* GetSuperStruct(); }; struct UClass:UStruct{}; struct UFunction:UStruct{};
struct FFrame { UObject* Object(); UFunction* Node(); FFrame* PreviousFrame(); uint8* Locals(); };
struct UnrealScriptFunctionCallableContext { UObject* Context; FFrame& TheStack; void* RESULT_DECL; };
namespace UObjectGlobals { template<class T> T StaticFindObject(UObject*,UObject*,const wchar_t*); UObject* FindFirstOf(const wchar_t*); }
}
