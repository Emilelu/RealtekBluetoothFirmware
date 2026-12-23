//
//  RealtekBTPatcher.hpp
//  RealtekBTPatcher
//
//  Created by Nguyen12345tt on 2026/12/06.
//  Copyright © 2026 Nguyen12345tt. All rights reserved.
//
//  Based on the IntelBTPatcher / IntelBluetoothFirmware skeleton
//  originally created by zxystd <zxystd@foxmail.com> and maintained by lshbluesky.
//  SPDX-License-Identifier: GPL-3.0-only
//

#ifndef RealtekBTPatcher_hpp
#define RealtekBTPatcher_hpp

#include <Headers/kern_patcher.hpp>
#include <IOKit/usb/IOUSBHostDevice.h>
#include <IOKit/usb/IOUSBHostInterface.h>
#include <IOKit/usb/IOUSBHostPipe.h>
#include <IOKit/usb/IOUSBHostIOSource.h>

#define DRV_NAME "rtbtp"

typedef struct {
    void *owner;
    IOMemoryDescriptor *dataBuffer;
    IOUSBHostCompletionAction action;
    IOUSBHostBundledCompletionAction bundledAction;
} AsyncOwnerData;

typedef struct __attribute__((packed)) {
    uint16_t opcode;
    uint8_t  len;
    uint8_t  data[];
} HciCommandHdr;

typedef struct __attribute__((packed)) {
    uint8_t  evt;
    uint8_t  len;
    uint8_t  data[];
} HciEventHdr;

class CRealtekBTPatcher {
public:
    bool init();
    void free();

    void processKext(KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size);

    static IOReturn newFindQueueRequest(void *that, unsigned short arg1, void *addr, unsigned short arg2, bool arg3, void **hciRequestPtr);

    static IOReturn newHostDeviceRequest(void *that, IOService *provider, StandardUSB::DeviceRequest &request, void *data, IOMemoryDescriptor *descriptor, unsigned int &length, IOUSBHostCompletion *completion, unsigned int timeout);
    static IOReturn newAsyncIO(void *that, IOMemoryDescriptor *dataBuffer, uint32_t dataBufferLength, IOUSBHostCompletion *completion, uint32_t completionTimeoutMs);
    static IOReturn newIOSourceIOCompletion(void *that, IOMemoryDescriptor *dataBuffer, uint32_t dataBufferLength, IOUSBHostCompletion *completion, uint32_t completionTimeoutMs);
    static IOReturn newIOSourceIORjj(void *that, IOMemoryDescriptor *dataBuffer, uint32_t dataBufferLength, uint32_t &bytesTransferred, uint32_t completionTimeoutMs);
    static IOReturn newIOSourceIOBundled(void *that, IOMemoryDescriptor *dataBuffer, uint32_t dataBufferLength, IOUSBHostBundledCompletion *completion, uint32_t completionTimeoutMs);
    static int newInitPipe(void *that, StandardUSB::EndpointDescriptor const *descriptor, StandardUSB::SuperSpeedEndpointCompanionDescriptor const *superDescriptor, AppleUSBHostController *controller, IOUSBHostDevice *device, IOUSBHostInterface *interface, unsigned char a7, unsigned short a8);
    static int newInitPipeConfig(void *that, StandardUSB::EndpointDescriptor const *descriptor, StandardUSB::ConfigurationDescriptor const *configDescriptor, AppleUSBHostController *controller, IOUSBHostDevice *device, IOUSBHostInterface *interface, unsigned char a7, unsigned short a8);
    static void *newCopyPipe(void *that, uint8_t address);

    static void captureRealtekInterruptPipe(void *that, StandardUSB::EndpointDescriptor const *descriptor, IOUSBHostDevice *device);
    static void enableIdlePolicy(IOService *service, void *pipe, uint8_t address);
    static bool isRealtekBTDevice(IOUSBHostDevice *device);

    mach_vm_address_t oldFindQueueRequest {};
    mach_vm_address_t oldHostDeviceRequest {};
    mach_vm_address_t oldAsyncIO {};
    mach_vm_address_t oldIOSourceIOCompletion {};
    mach_vm_address_t oldIOSourceIORjj {};
    mach_vm_address_t oldIOSourceIOBundled {};
    mach_vm_address_t oldInitPipe {};
    mach_vm_address_t oldInitPipeConfig {};
    mach_vm_address_t oldCopyPipe {};

    static void *_hookPipeInstance;
    static bool _iosSourceCompletionRouted;
    static bool _randomAddressInit;
};

#endif /* RealtekBTPatcher_hpp */
