#include "adsb/validator.hpp"

#include <cmath>
#include <iterator>

#include "adsb/message.hpp"

namespace adsb {
namespace {

// The absolute difference also covers receiver clocks that restart or wrap.
bool isRecent(double seen, double now) {
    return std::fabs(now - seen) <= FrameValidator::kConfirmationSeconds;
}

}  // namespace

Integrity FrameValidator::check(FrameBytes& frame, double time) {
    return frameLength(frame) == kLongFrameBytes ? checkLong(frame, time) : checkShort(frame, time);
}

Integrity FrameValidator::checkLong(FrameBytes& frame, double time) {
    const unsigned format = downlinkFormat(frame);
    const Integrity integrity = verifyAndCorrect(frame, correctErrors_);
    if (downlinkFormat(frame) != format || frameLength(frame) != kLongFrameBytes) {
        return Integrity::Invalid;  // a repair must not change the downlink format
    }
    if (integrity == Integrity::Valid &&
        (format == kDfExtendedSquitter ||
         (format == kDfExtendedSquitterNt && icaoAddressAnnounced(frame)))) {
        confirm(announcedAddress(frame), time);
    }
    return integrity;
}

Integrity FrameValidator::checkShort(const FrameBytes& frame, double time) {
    const std::uint32_t overlay = parityOverlay(frame);
    switch (downlinkFormat(frame)) {
        case kDfAllCallReply: {
            const std::uint32_t icao = announcedAddress(frame);
            if (overlay == 0) {
                confirm(icao, time);
                return Integrity::Valid;
            }
            return decodeInterrogator(overlay) && isConfirmed(icao, time) ? Integrity::Valid
                                                                          : Integrity::Invalid;
        }
        case kDfAltitudeReply:
        case kDfIdentityReply:
            return isConfirmed(overlay, time) ? Integrity::Valid : Integrity::Invalid;
        default:
            return Integrity::Invalid;
    }
}

void FrameValidator::confirm(std::uint32_t icao, double time) {
    if (!isRecent(lastSweep_, time)) {
        for (auto it = confirmed_.begin(); it != confirmed_.end();) {
            it = isRecent(it->second, time) ? std::next(it) : confirmed_.erase(it);
        }
        lastSweep_ = time;
    }
    confirmed_[icao] = time;
}

bool FrameValidator::isConfirmed(std::uint32_t icao, double time) const {
    const auto it = confirmed_.find(icao);
    return it != confirmed_.end() && isRecent(it->second, time);
}

}  // namespace adsb
