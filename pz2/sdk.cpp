#include "ppc_rt.h"
void hle_Pz2True(ppc::Ctx& c) { c.r[3] = 1; }   // DSPCheckInit
void hle_Pz2Zero(ppc::Ctx& c) { c.r[3] = 0; }   // SCCheckStatus: the settings are ready; every item is missing, so the SDK gives its defaults
// Draw done without a GPU: the "finish" arrives as an interrupt at once. The callback's word is the SDK's own (GXFinishInterruptHandler, 802C37D0).
#include "guest_call.h"
#include "hle/os.h"
namespace { bool finished = true; constexpr uint32_t kDoneKey = 0xF4000011u; }
void hle_Pz2SetDrawDone(ppc::Ctx& c) {
    finished = false; const uint32_t word = c.r[13] + uint32_t(-0x41bc);
    uc::os_sched().post_external([word] { finished = true; ppc::Ctx& ic = uc::os_sched().irq_ctx();
        if (uint32_t cb = ppc::rd32(ic, word)) uc::call_guest(ic, cb, {});
        uc::os_sched().wake_all(kDoneKey); }, uc::Sched::EventKind::Gx);
}
void hle_Pz2WaitDrawDone(ppc::Ctx& c) { uc::PendingHle pending(uc::os_sched(), c); uc::os_sched().safe_point(); while (!finished) uc::os_sched().block_on(kDoneKey); }
void hle_Pz2DrawDone(ppc::Ctx& c) { hle_Pz2SetDrawDone(c); hle_Pz2WaitDrawDone(c); }
// OSSleepTicks' alarm (802A08B0): the SDK looks the thread up in its list of active threads, which the host scheduler does not keep; ask the scheduler instead.
void hle_Pz2WakeAlarm(ppc::Ctx& c) {
    uc::Thread* t = uc::os_sched().find(ppc::rd32(c, c.r[3] + 0x28)); uc::PendingHle pending(uc::os_sched(), c); if (t) uc::os_sched().resume(t);
}
// The controller is connected from the start: the game waits for the SDK's connection callback, which the Bluetooth driver would call.
void hle_Pz2KPADSetConnectCallback(ppc::Ctx& c) {
    const uint32_t channel = c.r[3], callback = c.r[4]; c.r[3] = 0;
    if (channel == 0 && callback) uc::os_sched().post_external([callback] { uc::call_guest(uc::os_sched().irq_ctx(), callback, {0, 0}); }, uc::Sched::EventKind::Gx);
}
// WPADGetInfoAsync(chan, info, callback): attached, battery full.
void hle_Pz2WPADGetInfo(ppc::Ctx& c) {
    const uint32_t channel = c.r[3], info = c.r[4], callback = c.r[5];
    if (channel) { c.r[3] = uint32_t(-1); return; }
    ppc::wr32(c, info, 1); ppc::wr32(c, info + 4, 0); ppc::wr32(c, info + 8, 1); ppc::wr32(c, info + 12, 0); ppc::wr32(c, info + 16, 0); ppc::wr8(c, info + 20, 4); ppc::wr8(c, info + 21, 1);
    if (callback) uc::os_sched().post_external([callback] { uc::call_guest(uc::os_sched().irq_ctx(), callback, {0, 0}); }, uc::Sched::EventKind::Gx);
    c.r[3] = 0;
}
// WPADControlSpeaker(chan, command, callback): there is no speaker in the hand; the SDK's own answer for that is an error to the callback.
void hle_Pz2WPADSpeaker(ppc::Ctx& c) {
    const uint32_t channel = c.r[3], callback = c.r[5];
    if (callback) uc::os_sched().post_external([callback, channel] { uc::call_guest(uc::os_sched().irq_ctx(), callback, {channel, uint32_t(-1)}); }, uc::Sched::EventKind::Gx);
    c.r[3] = uint32_t(-1);
}
// PPCMfhid2: paired singles, write pipe and locked cache are on (the movie decoder refuses to run without the last one).
void hle_Pz2Hid2(ppc::Ctx& c) { c.r[3] = 0xB0000000u; }
