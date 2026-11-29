#include "..\PtpUtil\W32TimeTuning.h"
#include "CppUnitTest.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

/*
w32time tuning: the High accuracy set, the checkbox's state, and what turning it on or off (or
uninstalling) writes. Only the parts that don't touch the registry.
*/

namespace Microsoft { namespace VisualStudio { namespace CppUnitTestFramework {
template<> inline std::wstring ToString<ETuningState>(const ETuningState& S) {
  switch (S) {
  case ETuningState::NotTuned: return L"NotTuned";
  case ETuningState::HighAccuracy: return L"HighAccuracy";
  case ETuningState::HighAccuracyExternal: return L"HighAccuracyExternal";
  case ETuningState::Policy: return L"Policy";
  }
  return L"?";
}
}}}

namespace PtpTests {

static int IndexOf(const wchar_t* Name) {
  for (int i = 0; i < TUNING_VALUE_COUNT; ++i)
    if (wcscmp(TuningValues[i].Name, Name) == 0)
      return i;
  Assert::Fail(Name);
  return -1;
}

//Windows' defaults for a standalone computer: UtilizeSslTimeData absent, as it often is
static STuning Untuned() {
  STuning t;
  ZeroMemory(&t, sizeof(t));
  t.NtpClientKey = true;
  t.Values[IndexOf(L"MinPollInterval")] = { true, 10 };
  t.Values[IndexOf(L"MaxPollInterval")] = { true, 15 };
  t.Values[IndexOf(L"UpdateInterval")] = { true, 360000 };
  t.Values[IndexOf(L"FrequencyCorrectRate")] = { true, 4 };
  t.Values[IndexOf(L"SpikeWatchPeriod")] = { true, 900 };
  t.Values[IndexOf(L"SpecialPollInterval")] = { true, 604800 };
  return t;
}

static STuning High() {
  STuning t;
  HighAccuracyTuning(t);
  return t;
}

static const STuningChange* FindChange(const STuningPlan& Plan, const wchar_t* Name) {
  int index = IndexOf(Name);
  for (int i = 0; i < Plan.Count; ++i)
    if (Plan.Changes[i].Index == index)
      return &Plan.Changes[i];
  return nullptr;
}

TEST_CLASS(HighAccuracySetTests) {
public:
  TEST_METHOD(Values) {
    STuning t = High();
    Assert::AreEqual(6ul, t.Values[IndexOf(L"MinPollInterval")].Value);
    Assert::AreEqual(6ul, t.Values[IndexOf(L"MaxPollInterval")].Value);
    Assert::AreEqual(100ul, t.Values[IndexOf(L"UpdateInterval")].Value);
    Assert::AreEqual(2ul, t.Values[IndexOf(L"FrequencyCorrectRate")].Value);
    Assert::AreEqual(60ul, t.Values[IndexOf(L"SpikeWatchPeriod")].Value);
    Assert::AreEqual(0ul, t.Values[IndexOf(L"UtilizeSslTimeData")].Value);
    Assert::AreEqual(64ul, t.Values[IndexOf(L"SpecialPollInterval")].Value);
    Assert::IsTrue(TuningValues[IndexOf(L"SpecialPollInterval")].Key == ETuningKey::NtpClient);
  }

  TEST_METHOD(OnlySecureTimeSeedingNeedsReboot) {
    for (int i = 0; i < TUNING_VALUE_COUNT; ++i)
      Assert::AreEqual(i == IndexOf(L"UtilizeSslTimeData"), TuningValues[i].NeedsReboot, TuningValues[i].Name);
  }

  TEST_METHOD(IsHighAccuracy_AllMustMatch) {
    Assert::IsTrue(IsHighAccuracy(High()));
    Assert::IsFalse(IsHighAccuracy(Untuned()));
    for (int i = 0; i < TUNING_VALUE_COUNT; ++i) {
      STuning t = High();
      t.Values[i].Value += 1;
      Assert::IsFalse(IsHighAccuracy(t), TuningValues[i].Name);
    }
  }

  TEST_METHOD(IsHighAccuracy_AbsentIsNotHighAccuracy) {
    //an absent UtilizeSslTimeData means Secure Time Seeding is on (except on Server 2025)
    STuning t = High();
    t.Values[IndexOf(L"UtilizeSslTimeData")] = { false, 0 };
    Assert::IsFalse(IsHighAccuracy(t));
  }

  TEST_METHOD(IsHighAccuracy_NoNtpClientKey) {
    STuning t = High();
    t.NtpClientKey = false;
    t.Values[IndexOf(L"SpecialPollInterval")] = { false, 0 };
    Assert::IsTrue(IsHighAccuracy(t));
  }
};

TEST_CLASS(TuningStateTests) {
public:
  TEST_METHOD(States) {
    Assert::AreEqual(ETuningState::NotTuned, TuningState(Untuned(), false, false));
    Assert::AreEqual(ETuningState::HighAccuracy, TuningState(High(), true, false));
    Assert::AreEqual(ETuningState::HighAccuracyExternal, TuningState(High(), false, false));
  }

  TEST_METHOD(PolicyWins) {
    Assert::AreEqual(ETuningState::Policy, TuningState(Untuned(), false, true));
    Assert::AreEqual(ETuningState::Policy, TuningState(High(), true, true));
  }

  TEST_METHOD(OutOfDateCopyCountsForNothing) {
    Assert::AreEqual(ETuningState::NotTuned, TuningState(Untuned(), true, false));
  }
};

TEST_CLASS(PlanTuningTests) {
public:
  TEST_METHOD(TurnOn_SavesCopyThenWritesOnlyWhatDiffers) {
    STuning current = Untuned();
    current.Values[IndexOf(L"FrequencyCorrectRate")] = { true, 2 };   //already right
    STuningPlan plan;
    PlanTuning(true, current, nullptr, plan);
    Assert::IsTrue(plan.SaveCopy);
    Assert::IsFalse(plan.DeleteCopy);
    Assert::AreEqual(TUNING_VALUE_COUNT - 1, plan.Count);
    Assert::IsNull(FindChange(plan, L"FrequencyCorrectRate"));
    const STuningChange* c = FindChange(plan, L"SpikeWatchPeriod");
    Assert::IsNotNull(c);
    Assert::IsTrue(c->Value.Present);
    Assert::AreEqual(60ul, c->Value.Value);
  }

  TEST_METHOD(TurnOn_SecureTimeSeedingChangeNeedsReboot) {
    STuningPlan plan;
    PlanTuning(true, Untuned(), nullptr, plan);
    Assert::IsTrue(plan.NeedsReboot);

    STuning current = Untuned();
    current.Values[IndexOf(L"UtilizeSslTimeData")] = { true, 0 };
    PlanTuning(true, current, nullptr, plan);
    Assert::IsFalse(plan.NeedsReboot);
  }

  TEST_METHOD(TurnOn_ReplacesAnOutOfDateCopy) {
    STuning stale = Untuned();
    STuningPlan plan;
    PlanTuning(true, Untuned(), &stale, plan);
    Assert::IsTrue(plan.SaveCopy);
  }

  TEST_METHOD(TurnOn_AlreadyOn_Nothing) {
    STuning saved = Untuned();
    STuningPlan plan;
    PlanTuning(true, High(), &saved, plan);   //by this program: the copy is kept
    Assert::IsTrue(plan.Empty());
    PlanTuning(true, High(), nullptr, plan);  //by something else: nothing to save
    Assert::IsTrue(plan.Empty());
  }

  TEST_METHOD(TurnOff_RestoresAndDeletesCopy) {
    STuning saved = Untuned();
    STuningPlan plan;
    PlanTuning(false, High(), &saved, plan);
    Assert::IsFalse(plan.SaveCopy);
    Assert::IsTrue(plan.DeleteCopy);
    Assert::AreEqual(TUNING_VALUE_COUNT, plan.Count);
    const STuningChange* c = FindChange(plan, L"MaxPollInterval");
    Assert::IsNotNull(c);
    Assert::AreEqual(15ul, c->Value.Value);
    Assert::IsTrue(plan.NeedsReboot);
  }

  TEST_METHOD(TurnOff_AbsentValueIsDeleted) {
    STuning saved = Untuned();   //UtilizeSslTimeData absent
    STuningPlan plan;
    PlanTuning(false, High(), &saved, plan);
    const STuningChange* c = FindChange(plan, L"UtilizeSslTimeData");
    Assert::IsNotNull(c);
    Assert::IsFalse(c->Value.Present);
  }

  TEST_METHOD(TurnOff_ChangedBySomethingElse_LeftAloneCopyDeleted) {
    //High accuracy set by this program, then retuned some other way: that tuning stays
    STuning saved = Untuned();
    STuning retuned = High();
    retuned.Values[IndexOf(L"MaxPollInterval")] = { true, 4 };
    STuningPlan plan;
    PlanTuning(false, retuned, &saved, plan);
    Assert::AreEqual(0, plan.Count);
    Assert::IsTrue(plan.DeleteCopy);
    Assert::IsFalse(plan.NeedsReboot);
  }

  TEST_METHOD(TurnOff_SetBySomethingElse_LeftAlone) {
    STuningPlan plan;
    PlanTuning(false, High(), nullptr, plan);
    Assert::IsTrue(plan.Empty());
  }

  TEST_METHOD(TurnOff_NotTuned_Nothing) {
    STuningPlan plan;
    PlanTuning(false, Untuned(), nullptr, plan);
    Assert::IsTrue(plan.Empty());
  }

  TEST_METHOD(NoNtpClientKey_ItsValueIsLeftOut) {
    STuning current = Untuned();
    current.NtpClientKey = false;
    current.Values[IndexOf(L"SpecialPollInterval")] = { false, 0 };
    STuningPlan plan;
    PlanTuning(true, current, nullptr, plan);
    Assert::IsNull(FindChange(plan, L"SpecialPollInterval"));
    Assert::AreEqual(TUNING_VALUE_COUNT - 1, plan.Count);
  }

  TEST_METHOD(OnThenOff_RoundTrip) {
    STuning original = Untuned();
    STuningPlan on;
    PlanTuning(true, original, nullptr, on);
    Assert::IsTrue(on.SaveCopy);
    //what the registry holds afterwards
    STuning after = original;
    for (int i = 0; i < on.Count; ++i)
      after.Values[on.Changes[i].Index] = on.Changes[i].Value;
    Assert::IsTrue(IsHighAccuracy(after));

    STuningPlan off;
    PlanTuning(false, after, &original, off);
    for (int i = 0; i < off.Count; ++i)
      after.Values[off.Changes[i].Index] = off.Changes[i].Value;
    for (int i = 0; i < TUNING_VALUE_COUNT; ++i)
      Assert::IsTrue(after.Values[i] == original.Values[i], TuningValues[i].Name);
  }
};

}
