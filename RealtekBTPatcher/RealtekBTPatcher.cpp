//
//  RealtekBTPatcher.cpp
//  RealtekBTPatcher
//
//  Created by Nguyen12345tt on 2026/12/06.
//  Copyright © 2026 Nguyen12345tt. All rights reserved.
//
//  Based on the IntelBTPatcher / IntelBluetoothFirmware skeleton
//  originally created by zxystd <zxystd@foxmail.com> and maintained by lshbluesky.
//  SPDX-License-Identifier: GPL-3.0-only
//

#define __ACIDANTHERA_MAC_SDK 2600
#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>
#include <Headers/plugin_start.hpp>

#include "RealtekBTPatcher.hpp"

static CRealtekBTPatcher rtbtPatcher;
static CRealtekBTPatcher *callbackRTBTPatcher = nullptr;

static const char *bootargOff[] {
    "-rtbtcompatoff"
};

static const char *bootargDebug[] {
    "-rtbtcompatdbg"
};

static const char *bootargBeta[] {
    "-rtbtcompatbeta"
};

PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME),
    parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal | LiluAPI::AllowInstallerRecovery | LiluAPI::AllowSafeMode,
    bootargOff,
    arrsize(bootargOff),
    bootargDebug,
    arrsize(bootargDebug),
    bootargBeta,
    arrsize(bootargBeta),
    KernelVersion::MountainLion,
    KernelVersion::Tahoe,
    []() {
        rtbtPatcher.init();
    }
};

static const char *RealtekBTPatcher_IOBluetoothFamily[] {
    "/System/Library/Extensions/IOBluetoothFamily.kext/Contents/MacOS/IOBluetoothFamily"
};

static KernelPatcher::KextInfo RealtekBTPatcher_IOBluetoothInfo {
    "com.apple.iokit.IOBluetoothFamily",
    RealtekBTPatcher_IOBluetoothFamily,
    1,
    {true, true},
    {},
    KernelPatcher::KextInfo::Unloaded
};

static const char *RealtekBTPatcher_IOUSBHostFamily[] {
    "/System/Library/Extensions/IOUSBHostFamily.kext/Contents/MacOS/IOUSBHostFamily"
};

static KernelPatcher::KextInfo RealtekBTPatcher_IOUsbHostInfo {
    "com.apple.iokit.IOUSBHostFamily",
    RealtekBTPatcher_IOUSBHostFamily,
    1,
    {true, true},
    {},
    KernelPatcher::KextInfo::Unloaded
};

// USB idle suspend timeout in ms (default 2000 ms; pass rtbtidle=0 to disable)
static uint32_t idleTimeoutMs = 2000;
// Optional BLE workarounds on Monterey+ / Tahoe (enable with -rtbtlefix)
static bool enableBleFix = false;

void *CRealtekBTPatcher::_hookPipeInstance = nullptr;
bool CRealtekBTPatcher::_iosSourceCompletionRouted = false;
bool CRealtekBTPatcher::_randomAddressInit = false;

bool CRealtekBTPatcher::isRealtekBTDevice(IOUSBHostDevice *device)
{
    if (!device) {
        return false;
    }
    OSBoolean *loaded = OSDynamicCast(OSBoolean, device->getProperty("RealtekFirmwareLoaded"));
    return (loaded && loaded->isTrue());
}

bool CRealtekBTPatcher::init()
{
    DBGLOG(DRV_NAME, "%s", __PRETTY_FUNCTION__);
    callbackRTBTPatcher = this;
    PE_parse_boot_argn("rtbtidle", &idleTimeoutMs, sizeof(idleTimeoutMs));
    enableBleFix = checkKernelArgument("-rtbtlefix");

    if (getKernelVersion() < KernelVersion::Monterey) {
        lilu.onKextLoadForce(&RealtekBTPatcher_IOBluetoothInfo, 1,
        [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
            (void)user;
            callbackRTBTPatcher->processKext(patcher, index, address, size);
        }, this);
    } else {
        lilu.onKextLoadForce(&RealtekBTPatcher_IOUsbHostInfo, 1,
        [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
            (void)user;
            callbackRTBTPatcher->processKext(patcher, index, address, size);
        }, this);
    }
    return true;
}

void CRealtekBTPatcher::free()
{
    DBGLOG(DRV_NAME, "%s", __PRETTY_FUNCTION__);
}

void CRealtekBTPatcher::processKext(KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size)
{
    if (getKernelVersion() < KernelVersion::Monterey) {
        if (RealtekBTPatcher_IOBluetoothInfo.loadIndex == index) {
            KernelPatcher::RouteRequest findQueueRequestRequest {
                "__ZN25IOBluetoothHostController17FindQueuedRequestEtP22BluetoothDeviceAddresstbPP21IOBluetoothHCIRequest",
                newFindQueueRequest,
                oldFindQueueRequest
            };
            patcher.routeMultiple(index, &findQueueRequestRequest, 1, address, size);
            if (patcher.getError() != KernelPatcher::Error::NoError) {
                SYSLOG(DRV_NAME, "failed to resolve %s, error = %d", findQueueRequestRequest.symbol, patcher.getError());
                patcher.clearError();
            }
        }
    } else {
        if (RealtekBTPatcher_IOUsbHostInfo.loadIndex == index) {
            if (idleTimeoutMs) {
                KernelPatcher::RouteRequest copyPipeRequest {
                    "__ZN18IOUSBHostInterface8copyPipeEh",
                    newCopyPipe,
                    oldCopyPipe
                };
                patcher.routeMultiple(index, &copyPipeRequest, 1, address, size);
                if (patcher.getError() != KernelPatcher::Error::NoError) {
                    patcher.clearError();
                }
            }

            KernelPatcher::RouteRequest hostDeviceRequest {
                "__ZN15IOUSBHostDevice13deviceRequestEP9IOServiceRN11StandardUSB13DeviceRequestEPvP18IOMemoryDescriptorRjP19IOUSBHostCompletionj",
                newHostDeviceRequest,
                oldHostDeviceRequest
            };
            patcher.routeMultiple(index, &hostDeviceRequest, 1, address, size);
            if (patcher.getError() != KernelPatcher::Error::NoError) {
                patcher.clearError();
            }

            if (enableBleFix) {
                KernelPatcher::RouteRequest asyncIORequest {
                    "__ZN13IOUSBHostPipe2ioEP18IOMemoryDescriptorjP19IOUSBHostCompletionj",
                    newAsyncIO,
                    oldAsyncIO
                };
                patcher.routeMultiple(index, &asyncIORequest, 1, address, size);
                if (patcher.getError() != KernelPatcher::Error::NoError) {
                    patcher.clearError();
                }

                // macOS Tahoe: IOUSBHostPipe::io may tail-jump into one of the three
                // IOUSBHostIOSource::io overloads, so hook all of them.
                if (getKernelVersion() >= KernelVersion::Tahoe) {
                    KernelPatcher::RouteRequest iosourceIOCompletionRequest {
                        "__ZN17IOUSBHostIOSource2ioEP18IOMemoryDescriptorjP19IOUSBHostCompletionj",
                        newIOSourceIOCompletion,
                        oldIOSourceIOCompletion
                    };
                    patcher.routeMultiple(index, &iosourceIOCompletionRequest, 1, address, size);
                    if (patcher.getError() == KernelPatcher::Error::NoError) {
                        _iosSourceCompletionRouted = true;
                    } else {
                        patcher.clearError();
                    }

                    KernelPatcher::RouteRequest iosourceIORjjRequest {
                        "__ZN17IOUSBHostIOSource2ioEP18IOMemoryDescriptorjRjj",
                        newIOSourceIORjj,
                        oldIOSourceIORjj
                    };
                    patcher.routeMultiple(index, &iosourceIORjjRequest, 1, address, size);
                    if (patcher.getError() != KernelPatcher::Error::NoError) {
                        patcher.clearError();
                    }

                    KernelPatcher::RouteRequest iosourceIOBundledRequest {
                        "__ZN17IOUSBHostIOSource2ioEP18IOMemoryDescriptorjP26IOUSBHostBundledCompletionj",
                        newIOSourceIOBundled,
                        oldIOSourceIOBundled
                    };
                    patcher.routeMultiple(index, &iosourceIOBundledRequest, 1, address, size);
                    if (patcher.getError() != KernelPatcher::Error::NoError) {
                        patcher.clearError();
                    }
                }

                KernelPatcher::RouteRequest initPipeConfigRequest {
                    "__ZN13IOUSBHostPipe28initWithDescriptorsAndOwnersEPKN11StandardUSB18EndpointDescriptorEPKNS0_23ConfigurationDescriptorEP22AppleUSBHostControllerP15IOUSBHostDeviceP18IOUSBHostInterfaceht",
                    newInitPipeConfig,
                    oldInitPipeConfig
                };
                patcher.routeMultiple(index, &initPipeConfigRequest, 1, address, size);
                if (patcher.getError() != KernelPatcher::Error::NoError) {
                    patcher.clearError();
                }

                KernelPatcher::RouteRequest initPipeRequest {
                    "__ZN13IOUSBHostPipe28initWithDescriptorsAndOwnersEPKN11StandardUSB18EndpointDescriptorEPKNS0_37SuperSpeedEndpointCompanionDescriptorEP22AppleUSBHostControllerP15IOUSBHostDeviceP18IOUSBHostInterfaceht",
                    newInitPipe,
                    oldInitPipe
                };
                patcher.routeMultiple(index, &initPipeRequest, 1, address, size);
                if (patcher.getError() != KernelPatcher::Error::NoError) {
                    patcher.clearError();
                }
            }
        }
    }
}

#define HCI_OP_LE_START_ENCRYPTION      0x2019
#define MAX_HCI_BUF_LEN                 255
#define HCI_OP_RESET                    0x0c03
#define HCI_OP_LE_SET_SCAN_PARAM        0x200B
#define HCI_OP_LE_READ_REMOTE_FEATURES  0x2016
#define HCI_OP_LE_CREATE_CONNECTION     0x200D
#define HCI_OP_LE_CREATE_CONNECTION_CANCEL 0x200E
#define HCI_EVT_LE_META                 0x3E
#define HCI_EVT_LE_META_CONNECTION_COMPLETE 0x01
#define HCI_EVT_LE_META_READ_REMOTE_FEATURES_COMPLETE 0x04

IOReturn CRealtekBTPatcher::newFindQueueRequest(void *that, unsigned short arg1, void *addr, unsigned short arg2, bool arg3, void **hciRequestPtr)
{
    IOReturn ret = FunctionCast(newFindQueueRequest, callbackRTBTPatcher->oldFindQueueRequest)(that, arg1, addr, arg2, arg3, hciRequestPtr);
    if (ret != 0 && arg1 == HCI_OP_LE_START_ENCRYPTION) {
        ret = FunctionCast(newFindQueueRequest, callbackRTBTPatcher->oldFindQueueRequest)(that, arg1, addr, 0xffff, arg3, hciRequestPtr);
    }
    return ret;
}

static StandardUSB::DeviceRequest randomAddressRequest;
static const uint8_t randomAddressHci[9] = { 0x05, 0x20, 0x06, 0x94, 0x50, 0x64, 0xD0, 0x78, 0x6B };
static IOBufferMemoryDescriptor *writeHCIDescriptor = nullptr;
static int remoteReadSCount = 0;
static int g_leMetaStage = 0;
static void resetLeGate(const char *why);

IOReturn CRealtekBTPatcher::newHostDeviceRequest(void *that, IOService *provider, StandardUSB::DeviceRequest &request, void *data, IOMemoryDescriptor *descriptor, unsigned int &length, IOUSBHostCompletion *completion, unsigned int timeout)
{
    IOUSBHostDevice *dev = OSDynamicCast(IOUSBHostDevice, reinterpret_cast<OSObject *>(that));
    if (!isRealtekBTDevice(dev)) {
        return FunctionCast(newHostDeviceRequest, callbackRTBTPatcher->oldHostDeviceRequest)(that, provider, request, data, descriptor, length, completion, timeout);
    }

    HciCommandHdr *hdr = nullptr;
    char hciBuf[MAX_HCI_BUF_LEN] = {0};

    if (data == nullptr) {
        if (descriptor != nullptr &&
            (getKernelVersion() < KernelVersion::Sequoia || !descriptor->prepare(kIODirectionOut))) {
            if (descriptor->getLength() > 0) {
                descriptor->readBytes(0, hciBuf, min(descriptor->getLength(), (IOByteCount)MAX_HCI_BUF_LEN));
            }
            if (getKernelVersion() >= KernelVersion::Sequoia) {
                descriptor->complete(kIODirectionOut);
            }
        }
        hdr = (HciCommandHdr *)hciBuf;
        if (hdr->opcode == HCI_OP_LE_SET_SCAN_PARAM && hdr->len >= 6 && hdr->data[5] == 0x1) {
            if (!_randomAddressInit) {
                randomAddressRequest = request;
                randomAddressRequest.wLength = 9;
                unsigned int randLen = 9;
                if (writeHCIDescriptor == nullptr) {
                    writeHCIDescriptor = IOBufferMemoryDescriptor::withBytes(randomAddressHci, 9, kIODirectionInOut);
                }
                if (writeHCIDescriptor) {
                    writeHCIDescriptor->prepare(kIODirectionInOut);
                    FunctionCast(newHostDeviceRequest, callbackRTBTPatcher->oldHostDeviceRequest)(that, provider, randomAddressRequest, nullptr, writeHCIDescriptor, randLen, nullptr, timeout);
                    writeHCIDescriptor->complete(kIODirectionInOut);
                }
                _randomAddressInit = true;
            }
        } else if (enableBleFix && hdr->opcode == HCI_OP_LE_READ_REMOTE_FEATURES) {
            // #514 single-event injection: arm the completion rewrite for the first real
            // LE Read Remote Features Complete (LE Meta 0x04). The fake LE Data Length
            // Change is appended to that same transfer, so do NOT resend 0x2016.
            remoteReadSCount = 1;
            g_leMetaStage = 0;
        }
    } else {
        hdr = (HciCommandHdr *)data;
    }

    if (hdr) {
        if (hdr->opcode == HCI_OP_LE_CREATE_CONNECTION ||
            hdr->opcode == HCI_OP_LE_CREATE_CONNECTION_CANCEL)
            resetLeGate("LE Create Connection / Cancel");
        if (hdr->opcode == HCI_OP_RESET) {
            _randomAddressInit = false;
            resetLeGate("HCI Reset");
        }
    }

    return FunctionCast(newHostDeviceRequest, callbackRTBTPatcher->oldHostDeviceRequest)(that, provider, request, data, descriptor, length, completion, timeout);
}

#define HCI_EVT_DISCONNECTION_COMPLETE     0x05

static void resetLeGate(const char *why)
{
    if (remoteReadSCount != 0 || g_leMetaStage != 0)
        IOLog("RealtekBTPatcher: [gate] reset remoteReadSCount=%d g_leMetaStage=%d (%s)\n",
              remoteReadSCount, g_leMetaStage, why ? why : "");
    remoteReadSCount = 0;
    g_leMetaStage = 0;
}

// #514: LE Data Length Change (LE Meta subevent 0x07, no status byte -> handle at [3][4]).
// bluetoothd stalls at LE_READY_WAIT_FOR_LENGTH after PHY until it sees this. 27 octets / 328 us tx+rx.
static uint8_t fakeDataLengthChangeEvent[13] = { 0x3E, 0x0B, 0x07, 0x00, 0x00, 0x1B, 0x00, 0x48, 0x01, 0x1B, 0x00, 0x48, 0x01 };

// macOS 26.7.3 LeConnectionManager::stackWillStop bug: after a successful LE Create Connection
// Cancel the controller returns its Command Complete (status 0) and connectionCancelCb moves the
// manager to Cancelled(3), but for a long-idle pending connection no LE Connection Complete
// (status 0x02) follows.  Append the missing event to the same Command Complete transfer
// (status 0x02 = Unknown Connection Identifier, handle 0).
static uint8_t fakeLeConnectionCompleteEvent[21] = {
    0x3E, 0x13, 0x01, 0x02, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00
};

// Rewrites one HCI event transfer in place (single-event injection):
//  - clears LE Data Packet Length Extension (bit 5) in the LE Read Local Supported Features
//    Command Complete;
//  - on the FIRST real LE Read Remote Features Complete (LE Meta 0x04) appends one 13-byte
//    LE Data Length Change event to the same transfer (handle from the real event);
//  - after a successful LE Create Connection Cancel Command Complete appends the missing
//    LE Connection Complete event.
// Do NOT inject LE PHY Update Complete (0x0C) on macOS 26.7.3: it makes the RTL8821CE re-run
// PHY negotiation and soft-reset the whole Bluetooth stack.
static void rewriteHciEvent(IOMemoryDescriptor *dataBuffer, uint32_t &bytesTransferred)
{
    if (dataBuffer == nullptr || bytesTransferred < sizeof(HciEventHdr))
        return;

    uint32_t origLen = bytesTransferred;
    uint32_t allocLen = origLen + sizeof(fakeDataLengthChangeEvent) + sizeof(fakeLeConnectionCompleteEvent) + 8;
    void *buffer = IOMalloc(allocLen);
    if (buffer == nullptr)
        return;

    if (dataBuffer->getLength() > 0 &&
        (getKernelVersion() < KernelVersion::Sequoia || !dataBuffer->prepare(kIODirectionInOut))) {
        dataBuffer->readBytes(0, buffer, origLen);
        HciEventHdr *hdr = (HciEventHdr *)buffer;
        bool hdrComplete = ((uint32_t)hdr->len + sizeof(HciEventHdr)) <= origLen;

        if (hdrComplete && hdr->evt == HCI_EVT_DISCONNECTION_COMPLETE)
            resetLeGate("HCI Disconnection Complete");
        if (hdrComplete && hdr->evt == HCI_EVT_LE_META && hdr->len >= 2 &&
            hdr->data[0] == HCI_EVT_LE_META_CONNECTION_COMPLETE)
            resetLeGate("LE Connection Complete");

        if (hdrComplete && hdr->evt == 0x0E && hdr->len >= 4 &&
            hdr->data[1] == (HCI_OP_LE_CREATE_CONNECTION_CANCEL & 0xFF) &&
            hdr->data[2] == (HCI_OP_LE_CREATE_CONNECTION_CANCEL >> 8) &&
            hdr->data[3] == 0x00) {
            uint32_t cancelLen = (uint32_t)sizeof(fakeLeConnectionCompleteEvent);
            if (dataBuffer->getLength() >= origLen + cancelLen) {
                memcpy((uint8_t *)buffer + origLen, fakeLeConnectionCompleteEvent, cancelLen);
                dataBuffer->writeBytes(0, buffer, origLen + cancelLen);
                bytesTransferred = origLen + cancelLen;
            }
        }

        if (hdrComplete && hdr->evt == 0x0E && hdr->len >= 12 &&
            hdr->data[1] == 0x03 && hdr->data[2] == 0x20 &&
            (hdr->data[4] & 0x20) != 0) {
            hdr->data[4] &= (uint8_t)~0x20;
            dataBuffer->writeBytes(0, buffer, origLen);
        }

        if (hdrComplete && hdr->evt == HCI_EVT_LE_META && hdr->len >= 4 &&
            hdr->data[0] == HCI_EVT_LE_META_READ_REMOTE_FEATURES_COMPLETE &&
            g_leMetaStage == 0) {
            g_leMetaStage = 1;
            remoteReadSCount = 0;
            uint32_t totalLen = (uint32_t)sizeof(fakeDataLengthChangeEvent);
            if (dataBuffer->getLength() >= origLen + totalLen) {
                uint8_t *dst = (uint8_t *)buffer + origLen;
                dst[0] = 0x3E; dst[1] = 0x0B; dst[2] = 0x07;
                dst[3] = hdr->data[2]; dst[4] = hdr->data[3];
                dst[5] = 0x1B; dst[6] = 0x00; dst[7] = 0x48; dst[8] = 0x01;
                dst[9] = 0x1B; dst[10] = 0x00; dst[11] = 0x48; dst[12] = 0x01;
                dataBuffer->writeBytes(0, buffer, origLen + totalLen);
                bytesTransferred = origLen + totalLen;
            }
        }

        if (getKernelVersion() >= KernelVersion::Sequoia)
            dataBuffer->complete(kIODirectionInOut);
    }
    IOFree(buffer, allocLen);
}

static void asyncIOCompletion(void *owner, void *parameter, IOReturn status, uint32_t bytesTransferred)
{
    AsyncOwnerData *asyncOwner = (AsyncOwnerData *)owner;
    rewriteHciEvent(asyncOwner->dataBuffer, bytesTransferred);
    if (asyncOwner->action) {
        asyncOwner->action(asyncOwner->owner, parameter, status, bytesTransferred);
    }
    delete asyncOwner;
}

static void asyncBundledCompletion(void *owner, uint32_t ioCompletionCount, IOMemoryDescriptor **dataBufferArray,
                                   void **parameter, IOReturn *statusArray, uint32_t *actualByteCountArray)
{
    AsyncOwnerData *asyncOwner = (AsyncOwnerData *)owner;
    if (asyncOwner->bundledAction && dataBufferArray && actualByteCountArray) {
        for (uint32_t i = 0; i < ioCompletionCount; i++) {
            uint32_t bytesTransferred = actualByteCountArray[i];
            rewriteHciEvent(dataBufferArray[i], bytesTransferred);
            actualByteCountArray[i] = bytesTransferred;
        }
        asyncOwner->bundledAction(asyncOwner->owner, ioCompletionCount, dataBufferArray, parameter, statusArray, actualByteCountArray);
    }
    delete asyncOwner;
}

static bool isHookedIOSource(void *that)
{
    return that != nullptr && that == CRealtekBTPatcher::_hookPipeInstance;
}

IOReturn CRealtekBTPatcher::newAsyncIO(void *that, IOMemoryDescriptor *dataBuffer, uint32_t bytesTransferred, IOUSBHostCompletion *completion, uint32_t completionTimeoutMs)
{
    // On Tahoe, IOUSBHostPipe::io tail-jumps into IOUSBHostIOSource::io, which is hooked below.
    // Wrapping here as well would wrap the same completion twice, so only do it when the
    // IOSource::io(Completion) route is absent.
    if (enableBleFix && !_iosSourceCompletionRouted && remoteReadSCount > 0 && that == _hookPipeInstance && completion) {
        AsyncOwnerData *ownerData = new AsyncOwnerData;
        ownerData->action = completion->action;
        ownerData->bundledAction = nullptr;
        ownerData->owner = completion->owner;
        ownerData->dataBuffer = dataBuffer;
        completion->action = asyncIOCompletion;
        completion->owner = ownerData;
    }
    return FunctionCast(newAsyncIO, callbackRTBTPatcher->oldAsyncIO)(that, dataBuffer, bytesTransferred, completion, completionTimeoutMs);
}

IOReturn CRealtekBTPatcher::newIOSourceIOCompletion(void *that, IOMemoryDescriptor *dataBuffer, uint32_t dataBufferLength, IOUSBHostCompletion *completion, uint32_t completionTimeoutMs)
{
    if (enableBleFix && isHookedIOSource(that) && remoteReadSCount > 0 && completion) {
        AsyncOwnerData *ownerData = new AsyncOwnerData;
        ownerData->action = completion->action;
        ownerData->bundledAction = nullptr;
        ownerData->owner = completion->owner;
        ownerData->dataBuffer = dataBuffer;
        IOUSBHostCompletion wrappedCompletion = *completion;
        wrappedCompletion.owner = ownerData;
        wrappedCompletion.action = asyncIOCompletion;
        IOReturn ret = FunctionCast(newIOSourceIOCompletion, callbackRTBTPatcher->oldIOSourceIOCompletion)(that, dataBuffer, dataBufferLength, &wrappedCompletion, completionTimeoutMs);
        if (ret != kIOReturnSuccess)
            delete ownerData;
        return ret;
    }
    return FunctionCast(newIOSourceIOCompletion, callbackRTBTPatcher->oldIOSourceIOCompletion)(that, dataBuffer, dataBufferLength, completion, completionTimeoutMs);
}

IOReturn CRealtekBTPatcher::newIOSourceIORjj(void *that, IOMemoryDescriptor *dataBuffer, uint32_t dataBufferLength, uint32_t &bytesTransferred, uint32_t completionTimeoutMs)
{
    IOReturn ret = FunctionCast(newIOSourceIORjj, callbackRTBTPatcher->oldIOSourceIORjj)(that, dataBuffer, dataBufferLength, bytesTransferred, completionTimeoutMs);
    if (enableBleFix && ret == kIOReturnSuccess && remoteReadSCount > 0 && isHookedIOSource(that))
        rewriteHciEvent(dataBuffer, bytesTransferred);
    return ret;
}

IOReturn CRealtekBTPatcher::newIOSourceIOBundled(void *that, IOMemoryDescriptor *dataBuffer, uint32_t dataBufferLength, IOUSBHostBundledCompletion *completion, uint32_t completionTimeoutMs)
{
    if (enableBleFix && isHookedIOSource(that) && remoteReadSCount > 0 && completion) {
        AsyncOwnerData *ownerData = new AsyncOwnerData;
        ownerData->action = nullptr;
        ownerData->bundledAction = completion->action;
        ownerData->owner = completion->owner;
        ownerData->dataBuffer = dataBuffer;
        IOUSBHostBundledCompletion wrappedCompletion = *completion;
        wrappedCompletion.owner = ownerData;
        wrappedCompletion.action = asyncBundledCompletion;
        IOReturn ret = FunctionCast(newIOSourceIOBundled, callbackRTBTPatcher->oldIOSourceIOBundled)(that, dataBuffer, dataBufferLength, &wrappedCompletion, completionTimeoutMs);
        if (ret != kIOReturnSuccess)
            delete ownerData;
        return ret;
    }
    return FunctionCast(newIOSourceIOBundled, callbackRTBTPatcher->oldIOSourceIOBundled)(that, dataBuffer, dataBufferLength, completion, completionTimeoutMs);
}

void CRealtekBTPatcher::captureRealtekInterruptPipe(void *that, StandardUSB::EndpointDescriptor const *descriptor, IOUSBHostDevice *device)
{
    if (!isRealtekBTDevice(device) || !descriptor) {
        return;
    }
    uint8_t epType = StandardUSB::getEndpointType(descriptor);
    if (epType == kIOUSBEndpointTypeInterrupt) {
        CRealtekBTPatcher::_hookPipeInstance = that;
    }
}

int CRealtekBTPatcher::newInitPipe(void *that, StandardUSB::EndpointDescriptor const *descriptor, StandardUSB::SuperSpeedEndpointCompanionDescriptor const *superDescriptor, AppleUSBHostController *controller, IOUSBHostDevice *device, IOUSBHostInterface *interface, unsigned char a7, unsigned short a8)
{
    int ret = FunctionCast(newInitPipe, callbackRTBTPatcher->oldInitPipe)(that, descriptor, superDescriptor, controller, device, interface, a7, a8);
    captureRealtekInterruptPipe(that, descriptor, device);
    return ret;
}

int CRealtekBTPatcher::newInitPipeConfig(void *that, StandardUSB::EndpointDescriptor const *descriptor, StandardUSB::ConfigurationDescriptor const *configDescriptor, AppleUSBHostController *controller, IOUSBHostDevice *device, IOUSBHostInterface *interface, unsigned char a7, unsigned short a8)
{
    int ret = FunctionCast(newInitPipeConfig, callbackRTBTPatcher->oldInitPipeConfig)(that, descriptor, configDescriptor, controller, device, interface, a7, a8);
    captureRealtekInterruptPipe(that, descriptor, device);
    return ret;
}

void *CRealtekBTPatcher::newCopyPipe(void *that, uint8_t address)
{
    void *pipe = FunctionCast(newCopyPipe, callbackRTBTPatcher->oldCopyPipe)(that, address);
    if (pipe) {
        enableIdlePolicy(static_cast<IOService *>(that), pipe, address);
    }
    return pipe;
}

void CRealtekBTPatcher::enableIdlePolicy(IOService *service, void *pipe, uint8_t address)
{
    IOUSBHostInterface *interface = OSDynamicCast(IOUSBHostInterface, service);
    IOUSBHostDevice *device = interface ? OSDynamicCast(IOUSBHostDevice, interface->getProvider()) : nullptr;
    if (!isRealtekBTDevice(device)) {
        return;
    }

    const StandardUSB::InterfaceDescriptor *ifDesc = interface->getInterfaceDescriptor();
    if (!ifDesc || ifDesc->bInterfaceClass != 0xE0) {
        return;
    }

    IOReturn interfaceRet = interface->IOUSBHostInterface::setIdlePolicy(idleTimeoutMs);
    IOReturn pipeRet = kIOReturnSuccess;
    if ((address & 0x80) != 0 && ifDesc->bInterfaceNumber == 0) {
        pipeRet = static_cast<IOUSBHostPipe *>(pipe)->IOUSBHostPipe::setIdlePolicy(idleTimeoutMs);
    }
    DBGLOG(DRV_NAME, "idle policy %u ms: interface %u (0x%x), pipe 0x%02x (0x%x)",
           idleTimeoutMs, ifDesc->bInterfaceNumber, interfaceRet, address, pipeRet);
    if (interfaceRet == kIOReturnSuccess && pipeRet == kIOReturnSuccess) {
        interface->setProperty("IdlePolicyMs", idleTimeoutMs, 32);
    }
}
