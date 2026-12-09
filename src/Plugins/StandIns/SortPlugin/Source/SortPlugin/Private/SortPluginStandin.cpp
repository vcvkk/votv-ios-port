// Bodies for the /Script/SortPlugin stand-in. Clean-room: written from the function names and parameters only.
#include "SortPluginStandin.h"
#include "Modules/ModuleManager.h"
#include "GameFramework/Actor.h"
#include "Algo/StableSort.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, SortPlugin)

namespace
{
	template <typename T, typename Less>
	void StableSortWith(TArray<T>& Array, Less&& IsLess)
	{
		// Merge sort: a Blueprint predicate need not be a strict weak order, and this never reads out of range.
		Algo::StableSort(Array, Forward<Less>(IsLess));
	}
}

void USortPluginBPLibrary::ClosestActor(const TArray<AActor*>& Array, const AActor* Origin, AActor*& Closest, float& Distance, int32& Index)
{
	Closest = nullptr;
	Distance = 0.f;
	Index = INDEX_NONE;
	if (!Origin)
	{
		return;
	}
	const FVector From = Origin->GetActorLocation();
	float Best = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Array.Num(); ++i)
	{
		const AActor* A = Array[i];
		if (!A || A == Origin)
		{
			continue;
		}
		const float D = FVector::DistSquared(From, A->GetActorLocation());
		if (D < Best)
		{
			Best = D;
			Closest = Array[i];
			Index = i;
		}
	}
	if (Closest)
	{
		Distance = FMath::Sqrt(Best);
	}
}

void USortPluginBPLibrary::ClosestLocation(const TArray<FVector>& Array, FVector Origin, FVector& Closest, float& Distance, int32& Index)
{
	Closest = FVector::ZeroVector;
	Distance = 0.f;
	Index = INDEX_NONE;
	float Best = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Array.Num(); ++i)
	{
		const float D = FVector::DistSquared(Origin, Array[i]);
		if (D < Best)
		{
			Best = D;
			Index = i;
		}
	}
	if (Index != INDEX_NONE)
	{
		Closest = Array[Index];
		Distance = FMath::Sqrt(Best);
	}
}

TArray<AActor*> USortPluginBPLibrary::PredicateSortActor(TArray<AActor*> Array, const FActorSortDelegate& PredicateFunction, bool InvertResult)
{
	PredicateSortActorRef(Array, PredicateFunction, InvertResult);
	return Array;
}

void USortPluginBPLibrary::PredicateSortActorRef(TArray<AActor*>& Array, const FActorSortDelegate& PredicateFunction, bool InvertResult)
{
	if (!PredicateFunction.IsBound())
	{
		return;
	}
	StableSortWith(Array, [&](AActor* A, AActor* B)
	{
		bool bResult = false;
		PredicateFunction.Execute(A, B, bResult);
		return InvertResult ? !bResult : bResult;
	});
}

TArray<FString> USortPluginBPLibrary::PredicateSortString(TArray<FString> Array, const FStringSortDelegate& PredicateFunction, bool InvertResult)
{
	if (PredicateFunction.IsBound())
	{
		StableSortWith(Array, [&](const FString& A, const FString& B)
		{
			bool bResult = false;
			PredicateFunction.Execute(A, B, bResult);
			return InvertResult ? !bResult : bResult;
		});
	}
	return Array;
}

TArray<FVector> USortPluginBPLibrary::ReverseVector(const TArray<FVector>& Array)
{
	TArray<FVector> Out;
	Out.Reserve(Array.Num());
	for (int32 i = Array.Num() - 1; i >= 0; --i)
	{
		Out.Add(Array[i]);
	}
	return Out;
}

TArray<FString> USortPluginBPLibrary::SplitString(FString String, FString Separator, TEnumAsByte<ESearchCase::Type> SearchCase, bool RemoveEmptyString)
{
	TArray<FString> Out;
	if (Separator.IsEmpty())
	{
		if (!(RemoveEmptyString && String.IsEmpty()))
		{
			Out.Add(String);
		}
		return Out;
	}
	int32 Start = 0;
	while (true)
	{
		const int32 At = String.Find(Separator, SearchCase, ESearchDir::FromStart, Start);
		const FString Part = At == INDEX_NONE ? String.Mid(Start) : String.Mid(Start, At - Start);
		if (!(RemoveEmptyString && Part.IsEmpty()))
		{
			Out.Add(Part);
		}
		if (At == INDEX_NONE)
		{
			break;
		}
		Start = At + Separator.Len();
	}
	return Out;
}

TSet<AActor*> USortPluginBPLibrary::ToActorSet(const TArray<AActor*>& Array)
{
	return TSet<AActor*>(Array);
}
