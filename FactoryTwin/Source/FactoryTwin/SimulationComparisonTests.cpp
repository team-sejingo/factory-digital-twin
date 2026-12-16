#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SimulationSubsystem.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTwinComparisonTest,"FactoryTwin.Simulation.FleetRecommendation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTwinComparisonTest::RunTest(const FString& Parameters)
{
    TArray<FSimResult> Results;
    auto Add=[&](int32 Count,float Output){FSimResult R;R.AgvCount=Count;R.Throughput=Output;Results.Add(R);};
    TestEqual(TEXT("No data has no recommendation"),USimulationSubsystem::RecommendAgvCount(Results),0);
    Add(4,14);Add(1,6);Add(3,14);Add(2,12);
    TestEqual(TEXT("Plateau prefers fewer vehicles independent of result ordering"),USimulationSubsystem::RecommendAgvCount(Results),3);
    Results[0].Throughput=15;
    TestEqual(TEXT("Higher output wins over a smaller fleet"),USimulationSubsystem::RecommendAgvCount(Results),4);
    for(auto& R:Results)R.Throughput=0;
    TestEqual(TEXT("Zero completions cannot justify a recommendation"),USimulationSubsystem::RecommendAgvCount(Results),0);
    Results.Empty();Add(2,12);Add(3,12);Add(4,12);
    TestEqual(TEXT("Only compared counts are considered"),USimulationSubsystem::RecommendAgvCount(Results),2);
    return true;
}
#endif
