/*
 * SAPI, which is part of Windows, called through its automation interface: it
 * needs no headers of its own, only names looked up at run time.
 */
#include "platform/speech.h"

#include "kit/base.h"

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>

#include <oleauto.h>

enum { SPEAK_ASYNC = 1, SPEAK_PURGE = 2, SPEAK_NOT_XML = 16 };

static IDispatch *voice;
static DISPID speak, status, running;
static int tried;

static DISPID name(IDispatch *d, const wchar_t *text) {
    wchar_t copy[32];
    LPOLESTR p = copy;
    DISPID id = DISPID_UNKNOWN;
    IID none;
    memset(&none, 0, sizeof(none));
    wcsncpy(copy, text, 31);
    copy[31] = 0;
    IDispatch_GetIDsOfNames(d, &none, &p, 1, LOCALE_USER_DEFAULT, &id);
    return id;
}

int speech_available(void) {
    if (tried) return voice != NULL;
    tried = 1;
    CLSID id;
    if (FAILED(CLSIDFromProgID(L"SAPI.SpVoice", &id))) return 0;
    if (FAILED(CoCreateInstance(&id, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&voice))) voice = NULL;
    if (!voice) return 0;
    speak = name(voice, L"Speak");
    status = name(voice, L"Status");
    if (speak == DISPID_UNKNOWN) {
        IDispatch_Release(voice);
        voice = NULL;
    }
    return voice != NULL;
}

void speech_say(const char *utf8) {
    if (!speech_available()) return;
    IID none;
    memset(&none, 0, sizeof(none));
    wchar_t *w = k_utf8_to_wide(utf8);
    VARIANTARG a[2]; /* in reverse order */
    VariantInit(&a[0]);
    VariantInit(&a[1]);
    V_VT(&a[1]) = VT_BSTR;
    V_BSTR(&a[1]) = SysAllocString(w);
    V_VT(&a[0]) = VT_I4;
    V_I4(&a[0]) = SPEAK_ASYNC | SPEAK_PURGE | SPEAK_NOT_XML;
    DISPPARAMS p = {a, NULL, 2, 0};
    IDispatch_Invoke(voice, speak, &none, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &p, NULL, NULL, NULL);
    VariantClear(&a[1]);
    k_free(w);
}

void speech_stop(void) {
    if (voice) speech_say("");
}

int speech_talking(void) {
    if (!voice || status == DISPID_UNKNOWN) return 0;
    IID none;
    memset(&none, 0, sizeof(none));
    VARIANT v, s;
    DISPPARAMS p = {NULL, NULL, 0, 0};
    int talking = 0;
    VariantInit(&v);
    VariantInit(&s);
    if (SUCCEEDED(IDispatch_Invoke(voice, status, &none, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &p, &v, NULL, NULL)) && V_VT(&v) == VT_DISPATCH) {
        if (!running) running = name(V_DISPATCH(&v), L"RunningState");
        if (SUCCEEDED(IDispatch_Invoke(V_DISPATCH(&v), running, &none, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &p, &s, NULL, NULL)))
            talking = V_I4(&s) != 1; /* 1 = done; 0 = about to start */
        VariantClear(&s);
    }
    VariantClear(&v);
    return talking;
}
