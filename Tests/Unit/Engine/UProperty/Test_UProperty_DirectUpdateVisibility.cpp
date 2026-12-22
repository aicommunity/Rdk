#include <gtest/gtest.h>
#include "rdk.h"

using namespace RDK;

class TestDirectUpdateComponent : public UNet
{
public:
    UProperty<double, TestDirectUpdateComponent, ptPubParameter> Threshold;

    TestDirectUpdateComponent()
        : Threshold("Threshold", this)
    {
    }

    TestDirectUpdateComponent* New(void) override { return new TestDirectUpdateComponent(); }

protected:
    virtual bool ADefault(void)
    {
        Threshold = 0.0;
        return true;
    }

    virtual bool ABuild(void) { return true; }
    virtual bool AReset(void) { return true; }
    virtual bool ACalculate(void) { return true; }
};

TEST(UPropertyDirectUpdate, SetDataDirectIsImmediatelyVisible)
{
    TestDirectUpdateComponent comp;
    comp.Threshold.SetDataDirect(0.123456);
    EXPECT_DOUBLE_EQ(comp.Threshold.GetData(), 0.123456);
    EXPECT_DOUBLE_EQ(comp.Threshold(), 0.123456);
}

TEST(UPropertyDirectUpdate, LastDirectUpdateWins)
{
    TestDirectUpdateComponent comp;
    comp.Threshold.SetDataDirect(0.1);
    comp.Threshold.SetDataDirect(0.2);
    comp.Threshold.SetDataDirect(0.3);
    EXPECT_DOUBLE_EQ(comp.Threshold.GetData(), 0.3);
}

namespace {
class TestPropertyOwner : public TestDirectUpdateComponent
{
public:
    int calls = 0;
    bool accept(const long long& value) {
        ++calls;
        return value >= 0;
    }
    UProperty<long long, TestPropertyOwner, ptPubParameter> limit;
    explicit TestPropertyOwner(bool locked)
        : limit("Limit", this, &TestPropertyOwner::accept, locked)
    {
        limit = 17;
    }
};
}

TEST(UPropertyDirectUpdate, ConstructorInvokesOwnerAndRejectedWritePreservesValue)
{
    for (bool locked : {false, true}) {
        TestPropertyOwner component(locked);
        EXPECT_EQ(component.GetCalculationDurationThreshold(), -1);
        EXPECT_EQ(component.GetMaxCalculationDuration(), -1);
        EXPECT_EQ(component.calls, 1);
        EXPECT_EQ(component.limit.GetData(), 17);
        EXPECT_THROW(component.limit = -2, UIProperty::EPropertySetterFail);
        EXPECT_EQ(component.calls, 2);
        EXPECT_EQ(component.limit.GetData(), 17);
        component.limit = 19;
        EXPECT_EQ(component.calls, 3);
        EXPECT_EQ(component.limit.GetData(), 19);
    }
}

