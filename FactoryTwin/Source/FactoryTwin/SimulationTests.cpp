#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SimulationSubsystem.h"
#include "Engine/GameInstance.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTwinReplayTest,"FactoryTwin.Simulation.ReplayAndIsolation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTwinReplayTest::RunTest(const FString& Parameters)
{
    UGameInstance* GI=NewObject<UGameInstance>();
    auto* Sim=NewObject<USimulationSubsystem>(GI);
    FString Json,Error;
    if(!TestTrue(TEXT("Bundled replay exists"),FFileHelper::LoadFileToString(Json,*(FPaths::ProjectContentDir()/TEXT("Simulation/FactoryTwin_Replay.json"))))) return false;
    if(!TestTrue(TEXT("Replay parses"),Sim->ApplyJson(Json,Error))) {AddError(Error);return false;}
    Sim->SetSelectedAgvCount(1);
    FSimSegment Segment; int32 Queue=0;
    TestTrue(TEXT("40 second boundary"),Sim->GetAgvSegmentAt(1,40,Segment,Queue));
    TestTrue(TEXT("Moves at 40"),Segment.Type==ESimSegmentType::Move);
    TestTrue(TEXT("P1 works at 58"),Sim->GetStationOperationAt(TEXT("P1"),58)==EOperationState::Working);
    TestEqual(TEXT("First completion before boundary"),Sim->CountCompletedAt(529.9),0);
    TestEqual(TEXT("First completion at 530"),Sim->CountCompletedAt(530),1);
    TestEqual(TEXT("One hour completed"),Sim->CountCompletedAt(3600),6);
    Sim->Seek(49); TestEqual(TEXT("Seek rewinds completion count"),Sim->CountCompletedAt(Sim->GetTimeSec()),0);
    Sim->SetMode(ETwinViewMode::Simulation); Sim->Play();
    TestTrue(TEXT("Simulation can play"),Sim->IsPlaying());
    Sim->SetMode(ETwinViewMode::Live); TestFalse(TEXT("Live mode pauses"),Sim->IsPlaying());
    Sim->Play(); TestFalse(TEXT("Live mode refuses playback"),Sim->IsPlaying());
    FString Invalid=Json.Replace(TEXT("\"stationId\": \"P1\""),TEXT("\"stationId\": \"INVALID\""));
    TestFalse(TEXT("Unknown station rejected"),Sim->ApplyJson(Invalid,Error));
    TestEqual(TEXT("Rejected data preserves old result"),Sim->CountCompletedAt(3600),6);
    Sim->SetSelectedAgvCount(9); TestEqual(TEXT("Invalid count ignored"),Sim->GetSelectedAgvCount(),1);
    return true;
}
#endif
