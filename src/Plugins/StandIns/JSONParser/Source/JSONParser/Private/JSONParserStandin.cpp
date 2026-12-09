// Bodies for the /Script/JSONParser stand-in. Clean-room: written from the function names and parameters only,
// on top of the engine's own Json module. A top-level JSON array is kept under the empty key ("padding").
#include "JSONParserStandin.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "JsonObjectConverter.h"
#include "UObject/UnrealType.h"
#include "Misc/ScopeLock.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, JSONParser)
DEFINE_LOG_CATEGORY_STATIC(LogJSONParserStandin, Log, All);

namespace
{
	const FString PaddingKey = FString();

	TSharedPtr<FJsonObject> ObjOf(const FSJsonObject& In)
	{
		return In.Object.IsValid() ? In.Object : MakeShared<FJsonObject>();
	}

	FSJsonObject Wrap(const TSharedPtr<FJsonObject>& Obj)
	{
		FSJsonObject Out;
		Out.Object = Obj.IsValid() ? Obj : MakeShared<FJsonObject>();
		return Out;
	}

	void SplitArray(const TArray<TSharedPtr<FJsonValue>>& Values, TArray<FSJsonObject>& Objects, TArray<bool>& Bools, TArray<float>& Numbers, TArray<FString>& Strings)
	{
		for (const TSharedPtr<FJsonValue>& V : Values)
		{
			if (!V.IsValid()) continue;
			switch (V->Type)
			{
			case EJson::Object: Objects.Add(Wrap(V->AsObject())); break;
			case EJson::Boolean: Bools.Add(V->AsBool()); break;
			case EJson::Number: Numbers.Add((float)V->AsNumber()); break;
			case EJson::String: Strings.Add(V->AsString()); break;
			default: break;
			}
		}
	}

	// Structs handed over by PrepareStructToFillItWithJson, filled later by FillStructWithJson.
	struct FPendingStruct { UScriptStruct* Type = nullptr; void* Data = nullptr; };
	FCriticalSection PendingLock;
	TMap<FString, FPendingStruct> Pending;
	int32 PendingCounter = 0;
}

void UJSONParserBPLibrary::BreakJson_Object(const FSJsonObject JSONObject, TMap<FString, FSJsonObject>& ObjectMap, TMap<FString, bool>& BoolMap, TMap<FString, float>& NumberMap, TMap<FString, FString>& StringMap, TArray<FSJsonObject>& ObjectArray, TArray<bool>& BoolArray, TArray<float>& NumberArray, TArray<FString>& StringArray)
{
	ObjectMap.Reset(); BoolMap.Reset(); NumberMap.Reset(); StringMap.Reset();
	ObjectArray.Reset(); BoolArray.Reset(); NumberArray.Reset(); StringArray.Reset();
	if (!JSONObject.Object.IsValid())
	{
		return;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : JSONObject.Object->Values)
	{
		const TSharedPtr<FJsonValue>& V = Field.Value;
		if (!V.IsValid()) continue;
		switch (V->Type)
		{
		case EJson::Object: ObjectMap.Add(Field.Key, Wrap(V->AsObject())); break;
		case EJson::Boolean: BoolMap.Add(Field.Key, V->AsBool()); break;
		case EJson::Number: NumberMap.Add(Field.Key, (float)V->AsNumber()); break;
		case EJson::String: StringMap.Add(Field.Key, V->AsString()); break;
		case EJson::Array: SplitArray(V->AsArray(), ObjectArray, BoolArray, NumberArray, StringArray); break;
		default: break;
		}
	}
}

FSJsonObject UJSONParserBPLibrary::MakeJson_Object(TMap<FString, FSJsonObject> ObjectMap, TMap<FString, bool> BoolMap, TMap<FString, float> NumberMap, TMap<FString, FString> StringMap, TArray<FSJsonObject> ObjectArray, TArray<bool> BoolArray, TArray<float> NumberArray, TArray<FString> StringArray)
{
	TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
	for (const auto& P : ObjectMap) Obj->SetObjectField(P.Key, ObjOf(P.Value));
	for (const auto& P : BoolMap) Obj->SetBoolField(P.Key, P.Value);
	for (const auto& P : NumberMap) Obj->SetNumberField(P.Key, P.Value);
	for (const auto& P : StringMap) Obj->SetStringField(P.Key, P.Value);
	TArray<TSharedPtr<FJsonValue>> Arr;
	for (const FSJsonObject& O : ObjectArray) Arr.Add(MakeShared<FJsonValueObject>(ObjOf(O)));
	for (bool B : BoolArray) Arr.Add(MakeShared<FJsonValueBoolean>(B));
	for (float N : NumberArray) Arr.Add(MakeShared<FJsonValueNumber>(N));
	for (const FString& S : StringArray) Arr.Add(MakeShared<FJsonValueString>(S));
	if (Arr.Num() > 0)
	{
		Obj->SetArrayField(PaddingKey, Arr);
	}
	return Wrap(Obj);
}

FString UJSONParserBPLibrary::JsonObjectToString(bool& successful, FSJsonObject mainObject, bool removeLineBreaks, bool addPadding)
{
	TSharedPtr<FJsonObject> Obj = ObjOf(mainObject);
	FString Out;
	const TArray<TSharedPtr<FJsonValue>>* Padded = nullptr;
	const bool bArrayRoot = addPadding && Obj->Values.Num() == 1 && Obj->TryGetArrayField(PaddingKey, Padded);
	if (removeLineBreaks)
	{
		auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		successful = bArrayRoot ? FJsonSerializer::Serialize(*Padded, Writer) : FJsonSerializer::Serialize(Obj.ToSharedRef(), Writer);
	}
	else
	{
		auto Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Out);
		successful = bArrayRoot ? FJsonSerializer::Serialize(*Padded, Writer) : FJsonSerializer::Serialize(Obj.ToSharedRef(), Writer);
	}
	return Out;
}

FSJsonObject UJSONParserBPLibrary::JsonStringToObject(FString JSON, bool removeAndSavePadding, bool& successful)
{
	TSharedPtr<FJsonValue> Root;
	TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(JSON);
	successful = FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid();
	if (!successful)
	{
		return Wrap(nullptr);
	}
	if (Root->Type == EJson::Object)
	{
		return Wrap(Root->AsObject());
	}
	TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
	if (Root->Type == EJson::Array)
	{
		Obj->SetArrayField(PaddingKey, Root->AsArray());
	}
	else
	{
		Obj->SetField(PaddingKey, Root);
	}
	successful = removeAndSavePadding || Root->Type == EJson::Array;
	return Wrap(Obj);
}

void UJSONParserBPLibrary::FillStructWithJson(FString structID, FSJsonObject json)
{
	FPendingStruct Target;
	{
		FScopeLock Lock(&PendingLock);
		if (!Pending.RemoveAndCopyValue(structID, Target))
		{
			UE_LOG(LogJSONParserStandin, Warning, TEXT("FillStructWithJson: unknown struct id %s"), *structID);
			return;
		}
	}
	if (Target.Type && Target.Data && json.Object.IsValid())
	{
		FJsonObjectConverter::JsonObjectToUStruct(json.Object.ToSharedRef(), Target.Type, Target.Data, 0, 0);
	}
}

DEFINE_FUNCTION(UJSONParserBPLibrary::execPrepareStructToFillItWithJson)
{
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FStructProperty>(nullptr);
	FStructProperty* Prop = CastField<FStructProperty>(Stack.MostRecentProperty);
	void* Addr = Stack.MostRecentPropertyAddress;
	P_FINISH;
	P_NATIVE_BEGIN;
	FString Id;
	if (Prop && Addr)
	{
		FScopeLock Lock(&PendingLock);
		Id = FString::Printf(TEXT("struct_%d"), ++PendingCounter);
		Pending.Add(Id, FPendingStruct{ Prop->Struct, Addr });
	}
	*(FString*)RESULT_PARAM = Id;
	P_NATIVE_END;
}

DEFINE_FUNCTION(UJSONParserBPLibrary::execStructToJsonObject)
{
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FStructProperty>(nullptr);
	FStructProperty* Prop = CastField<FStructProperty>(Stack.MostRecentProperty);
	void* Addr = Stack.MostRecentPropertyAddress;
	P_FINISH;
	P_NATIVE_BEGIN;
	TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
	if (Prop && Addr)
	{
		FJsonObjectConverter::UStructToJsonObject(Prop->Struct, Addr, Obj.ToSharedRef(), 0, 0);
	}
	*(FSJsonObject*)RESULT_PARAM = Wrap(Obj);
	P_NATIVE_END;
}
