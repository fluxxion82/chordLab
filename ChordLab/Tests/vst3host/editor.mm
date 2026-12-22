// The editor side of vst3host: see editor.h. Objective-C++ under ARC.

#import <Cocoa/Cocoa.h>
#import <objc/message.h>
#import <objc/runtime.h>

#include "editor.h"

#include "ChordLab-Shared.h"

#include <map>
#include <set>

namespace editor {

const int kPreview = static_cast<int>(kMsgTagPreview);
const int kPanic = static_cast<int>(kMsgTagPanic);
const int kError = static_cast<int>(kMsgTagError);
const int kSnapshot = static_cast<int>(kMsgTagSnapshot);
const int kRequestSnapshot = static_cast<int>(kMsgTagRequestSnapshot);
const int kSuggestPresets = static_cast<int>(kMsgTagSuggestPresets);
const int kPresetSuggestions = static_cast<int>(kMsgTagPresetSuggestions);
const int kCommand = static_cast<int>(kMsgTagCommand);
const int kChordAlternatives = static_cast<int>(kMsgTagChordAlternatives);
const int kAlternatives = static_cast<int>(kMsgTagAlternatives);

namespace {

std::vector<std::string> gErrors;
std::map<const void*, std::vector<Message>> gMessages;   // by controller: everything the plug-in sent it
std::set<Class> gRecorded;   // the controller classes whose onMessage::: records

/// The editor's view controller in `parent`: OpenWindow adds the controller's view to it, and an NSViewController
/// is its view's next responder.
NSViewController* controllerIn(void* parent) {
    NSView* view = (__bridge NSView*) parent;
    for (NSView* sub in view.subviews) {
        NSResponder* next = sub.nextResponder;
        if ([next isKindOfClass:[NSViewController class]] &&
            [next respondsToSelector:NSSelectorFromString(@"sendArbitraryMsgFromUI:::")])
            return (NSViewController*) next;
    }
    return nil;
}

/// Makes the class of `controller` record every message the plug-in sends it (iPlug2's delegate calls onMessage:::
/// on it), by controller and tag, and every kError's payload on its own as well, then run its own onMessage::: as
/// before, recording what that returned.
void recordErrors(NSViewController* controller) {
    Class cls = object_getClass(controller);
    if (gRecorded.count(cls)) return;
    const SEL selector = NSSelectorFromString(@"onMessage:::");
    Method method = class_getInstanceMethod(cls, selector);
    if (!method) return;
    using OnMessage = BOOL (*)(id, SEL, NSInteger, NSInteger, NSData*);
    const OnMessage original = (OnMessage) method_getImplementation(method);
    IMP recording = imp_implementationWithBlock(^BOOL(id self, NSInteger msgTag, NSInteger ctrlTag, NSData* msg) {
        std::string payload = msg ? std::string((const char*) msg.bytes, msg.length) : std::string();
        if (msgTag == kMsgTagError) gErrors.push_back(payload);
        std::vector<Message>& list = gMessages[(__bridge const void*) self];
        list.push_back(Message{static_cast<int>(msgTag), std::move(payload), false});
        const std::size_t index = list.size() - 1;
        const BOOL handled = original(self, selector, msgTag, ctrlTag, msg);
        // By index: the original may re-enter and record more messages, which can move the vector.
        std::vector<Message>& after = gMessages[(__bridge const void*) self];
        if (index < after.size()) after[index].handled = handled;
        return handled;
    });
    // On the class itself, so that the original stays the one its superclass chain would have run.
    if (!class_addMethod(cls, selector, recording, method_getTypeEncoding(method)))
        method_setImplementation(method, recording);
    gRecorded.insert(cls);
}

}  // namespace

void withPool(const std::function<void()>& body) {
    @autoreleasepool {
        body();
    }
}

void startApplication() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    }
}

void* makeParent(int width, int height) {
    @autoreleasepool {
        NSView* view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, width, height)];
        return (__bridge_retained void*) view;
    }
}

void releaseParent(void* parent) {
    @autoreleasepool {
        CFRelease(parent);   // the retain makeParent's __bridge_retained handed over
    }
}

bool hasController(void* parent) {
    @autoreleasepool {
        NSViewController* controller = controllerIn(parent);
        if (controller) recordErrors(controller);
        return controller != nil;
    }
}

bool send(void* parent, int tag, const std::string& json) {
    @autoreleasepool {
        NSViewController* controller = controllerIn(parent);
        if (!controller) return false;
        recordErrors(controller);
        NSData* data = [NSData dataWithBytes:json.data() length:json.size()];
        using Send = void (*)(id, SEL, NSInteger, NSInteger, NSData*);
        ((Send) objc_msgSend)(controller, NSSelectorFromString(@"sendArbitraryMsgFromUI:::"), tag, kNoCtrlTag, data);
        return true;
    }
}

std::vector<std::string> takeErrors() {
    std::vector<std::string> errors;
    errors.swap(gErrors);
    return errors;
}

std::vector<Message> takeMessages(void* parent) {
    @autoreleasepool {
        NSViewController* controller = controllerIn(parent);
        if (!controller) return {};
        std::vector<Message> messages;
        messages.swap(gMessages[(__bridge const void*) controller]);
        return messages;
    }
}

std::string clipboardToken(void* parent) {
    @autoreleasepool {
        NSViewController* controller = controllerIn(parent);
        if (!controller) return {};
        id token = [controller valueForKey:@"clipboardToken"];
        return [token isKindOfClass:[NSString class]] ? std::string([(NSString*) token UTF8String]) : std::string();
    }
}

}  // namespace editor
