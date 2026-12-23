/*
 * SAPI, which is part of Windows, called through its automation interface: it
 * needs no headers of its own, only names looked up at run time.
 */
#include "platform/speech.h"

#include "kit/base.h"

#include <wchar.h>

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

/* A property or a method, by its name. 0 = it could not be. */
static int invoke(IDispatch *d, const wchar_t *what, WORD how, VARIANTARG *arg, VARIANT *out) {
    IID none;
    DISPID id = name(d, what), put = DISPID_PROPERTYPUT;
    DISPPARAMS p = {arg, NULL, arg ? 1 : 0, 0};
    memset(&none, 0, sizeof(none));
    if (how == DISPATCH_PROPERTYPUTREF) p.rgdispidNamedArgs = &put, p.cNamedArgs = 1;
    if (out) VariantInit(out);
    return id != DISPID_UNKNOWN && SUCCEEDED(IDispatch_Invoke(d, id, &none, LOCALE_USER_DEFAULT, how, &p, out, NULL, NULL));
}

/* The language of a voice: the first of those that it says, in hexadecimal. */
static LANGID speaks(IDispatch *token) {
    VARIANTARG a;
    VARIANT v;
    LANGID l = 0;
    VariantInit(&a);
    V_VT(&a) = VT_BSTR;
    V_BSTR(&a) = SysAllocString(L"Language");
    if (invoke(token, L"GetAttribute", DISPATCH_METHOD, &a, &v)) {
        if (V_VT(&v) == VT_BSTR && V_BSTR(&v)) l = (LANGID)wcstoul(V_BSTR(&v), NULL, 16);
        VariantClear(&v);
    }
    VariantClear(&a);
    return l;
}

static void use(IDispatch *token) {
    VARIANTARG a;
    VariantInit(&a);
    V_VT(&a) = VT_DISPATCH;
    V_DISPATCH(&a) = token; /* it is not given away */
    invoke(voice, L"Voice", DISPATCH_PROPERTYPUTREF, &a, NULL);
}

void speech_language(const char *wanted, char *got, size_t size) {
    static IDispatch *usual;
    IDispatch *found = NULL;
    VARIANT list, count, v;
    wchar_t w[40] = L"", real[LOCALE_NAME_MAX_LENGTH] = L"";
    LANGID want = 0;
    if (got) *got = 0;
    if ((!voice && !wanted) || !speech_available()) return;
    if (!usual && invoke(voice, L"Voice", DISPATCH_PROPERTYGET, NULL, &v) && V_VT(&v) == VT_DISPATCH) usual = V_DISPATCH(&v); /* kept */
    if (!usual) return;
    if (wanted && *wanted && MultiByteToWideChar(CP_UTF8, 0, wanted, -1, w, 39)) want = LANGIDFROMLCID(LocaleNameToLCID(w, LOCALE_ALLOW_NEUTRAL_NAMES));
    LANGID now = speaks(usual);
    if (want && PRIMARYLANGID(want) != PRIMARYLANGID(now) && invoke(voice, L"GetVoices", DISPATCH_METHOD, NULL, &list)) {
        IDispatch *all = V_VT(&list) == VT_DISPATCH ? V_DISPATCH(&list) : NULL;
        if (all && invoke(all, L"Count", DISPATCH_PROPERTYGET, NULL, &count)) {
            for (LONG i = 0; i < V_I4(&count) && !found; i++) {
                VARIANTARG a;
                VariantInit(&a);
                V_VT(&a) = VT_I4, V_I4(&a) = i;
                if (!invoke(all, L"Item", DISPATCH_METHOD, &a, &v)) continue;
                if (V_VT(&v) == VT_DISPATCH && PRIMARYLANGID(speaks(V_DISPATCH(&v))) == PRIMARYLANGID(want)) found = V_DISPATCH(&v), now = speaks(found);
                else VariantClear(&v);
            }
        }
        VariantClear(&list);
    }
    use(found ? found : usual);
    if (found) IDispatch_Release(found);
    if (got && LCIDToLocaleName(MAKELCID(now, SORT_DEFAULT), real, LOCALE_NAME_MAX_LENGTH, 0)) WideCharToMultiByte(CP_UTF8, 0, real, -1, got, (int)size, NULL, NULL);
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
