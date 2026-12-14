#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SimulationSubsystem.h"
#include "Engine/GameInstance.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTwinTrafficTest,"FactoryTwin.Simulation.ContinuousTraffic",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTwinTrafficTest::RunTest(const FString& Parameters)
{
    auto* GI=NewObject<UGameInstance>();auto* Sim=NewObject<USimulationSubsystem>(GI);FString Json,Error;
    const FString ReplayPath=FPaths::ProjectContentDir()/TEXT("Simulation/FactoryTwin_Replay.json");
    if(!FFileHelper::LoadFileToString(Json,*ReplayPath))return false;
    if(!TestTrue(TEXT("Traffic replay parses"),Sim->ApplyJson(Json,Error)))return false;
    for(const auto& R:Sim->GetAllResults())
    {
        TMap<int32,double> Last;
        for(const auto& S:R.Timeline)
        {
            if(!S.bHasPathDistance){AddError(TEXT("Continuous path missing"));return false;}
            if(const double* D=Last.Find(S.AgvId);D && !FMath::IsNearlyEqual(*D,S.StartDistanceCm,0.001)){AddError(TEXT("Position jumps at segment boundary"));return false;}
            Last.Add(S.AgvId,S.EndDistanceCm);
        }
        Sim->SetSelectedAgvCount(R.AgvCount);
        for(double T=0;T<=Sim->GetDurationSec();T+=0.5)
        {
            double Ahead=0;
            for(int32 Id=1;Id<=R.AgvCount;++Id)
            {
                FSimSegment S;int32 Q=0;if(!Sim->GetAgvSegmentAt(Id,T,S,Q))return false;
                const double A=FMath::Clamp((T-S.StartSec)/(S.EndSec-S.StartSec),0.0,1.0);
                const double D=FMath::Lerp(S.StartDistanceCm,S.EndDistanceCm,A);
                if(Id>1 && Ahead-D<41.999){AddError(TEXT("Vehicle spacing violated during playback"));return false;}Ahead=D;
            }
        }
    }
    return true;
}
#endif
