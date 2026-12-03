// TouchMod.dylib — port du "new touch" (HandleNewTouch) de Cosmic_crossroads dans Miami Blitz (Subway Surfers 1.105)
// Algorithme recopié de HandleNewTouch (Cosmic) : 1er doigt, delta d'une image à l'autre, tolérance 15 px,
// pas deux fois la même direction, fin de toucher => AnalyzeSwipe puis HandleTap si rien déclenché.
// Réglage : bouton "NT" dans le jeu + Réglages iPhone > Miami Blitz Tojoky > New Touch.
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <dlfcn.h>
#include <sys/mman.h>

// RVA du binaire "subwaysurfers" de Miami_Blitz_by_sg9fex (Il2CppDumper)
#ifndef RVA_FIXEDUPDATE
#define RVA_FIXEDUPDATE 0x2F0BB0
#endif
#define RVA_UPDATE      0x2F0F24   /* InputManager.Update() */
#define RVA_CONVERT      0x2F15F8   /* InputManager.ConvertSwipeToInputEventAndRaise(Swipe, SwipeDir) */
#define RVA_ANALYZE      0x2F1250   /* InputManager.AnalyzeSwipe()  -> SwipeDir */
#define RVA_TAP          0x2F16EC   /* InputManager.HandleTap() */
#define RVA_SWIPE_CTOR   0x2F1818
#define RVA_SWIPE_KLASS  0x2E08FB8  /* slot qui contient la classe Swipe (rempli par le jeu) */
#define RVA_INIT_FLAG    0x2D42BC9  /* vaut 1 quand HandleControls a fini son initialisation */
#define RVA_OBJNEW       0x19BE420  /* il2cpp_codegen_object_new */
#define RVA_MOUSE        0xAFDF14
#define RVA_MOUSE_DOWN   0xAFDF80
#define RVA_MOUSE_UP     0xAFDFEC
#define RVA_MOUSE_POS    0xAFE058
#define RVA_TOUCHCOUNT   0xAFE464
#define RVA_TOUCHES      0xAFE340
#define RVA_TOUCHPOS     0xB1B244
#define RVA_TOUCHPHASE   0xB1B264
#define RVA_TIME         0xB1ADC4
#define RVA_FRAMECOUNT   0xB1B074
#define RVA_GETINSTANCE  0x2CDEC4  /* get_Instance() du singleton consulté par FixedUpdate */
#define RVA_INST_KLASS   0x2E05958  /* sa classe (le jeu la passe en argument) */
#define RVA_GETVALUE     0x90F34C   /* ReactiveProperty<bool>.get_Value */
#define RVA_MI_GETVALUE  0x2E10F30  /* MethodInfo de get_Value */
#define RVA_INIT_FLAG2   0x2D42BC7  /* init de FixedUpdate terminée */

#define OFF_CURSWIPE 0x48
enum { UP = 0, DOWN = 1, LEFT = 2, RIGHT = 3, NONE = 4 };
typedef struct { float x, y, z; } V3;
typedef struct { float x, y; } V2;

static uintptr_t base;
static void (*orig_FixedUpdate)(void *, const void *);
static void (*orig_Update)(void *, const void *);
static void (*Convert)(void *, void *, int, const void *);
static int  (*Analyze)(void *, void *, const void *);
static void *(*GetInstance)(void *);
static _Bool (*GetValue)(void *, const void *);
static void (*HandleTap)(void *, const void *);
static void (*SwipeCtor)(void *, const void *);
static void *(*ObjNew)(void *);
static _Bool (*MouseHeld)(void *, int, const void *);
static _Bool (*MouseDown)(void *, int, const void *);
static _Bool (*MouseUp)(void *, int, const void *);
static V3    (*MousePos)(void *, const void *);
static int   (*TouchCount)(void *, const void *);
static void *(*GetTouches)(void *, const void *);
static V2    (*TouchPos)(void *, const void *);
static int   (*TouchPhase)(void *, const void *);
static float (*GetTime)(void *, const void *);
static int   (*FrameCount)(void *, const void *);

// ---- réglage (Réglages iPhone) -------------------------------------------------------------
typedef const void *CFStringRef;
static CFStringRef (*cfMake)(const void *, const char *, uint32_t);
static unsigned char (*cfGetBool)(CFStringRef, CFStringRef, unsigned char *);
static unsigned char (*cfSync)(CFStringRef);
static void ui_tick(void);
static CFStringRef *cfCurApp;
static CFStringRef keyStr;
static int enabled = 1, tick = 0;

static void refresh(void) {
    if (!cfGetBool || !keyStr || !cfCurApp) return;
    unsigned char valid = 0;
    cfSync(*cfCurApp);
    unsigned char v = cfGetBool(keyStr, *cfCurApp, &valid);
    enabled = valid ? (v != 0) : 1;            // pas encore réglé => activé
}

// ---- petit bouton "NT" dans le jeu (UIKit via le runtime ObjC, sans en-têtes) ----------------
typedef void *id;
typedef struct { double x, y, w, h; } Rect;
static void *objcMsg;
static id (*getClass)(const char *);
static void *(*selReg)(const char *);
static void *(*allocPair)(id, const char *, size_t);
static void (*regPair)(void *);
static int (*addMethod)(void *, void *, void *, const char *);
static void (*cfSet)(CFStringRef, const void *, CFStringRef);
static const void **cfTrue, **cfFalse;
static id uiButton, uiWin;
#define MSG(T) ((T)objcMsg)
static void setTitleNT(void) {
    if (!uiButton) return;
    id str = MSG(id (*)(id, void *, const char *))(getClass("NSString"), selReg("stringWithUTF8String:"), enabled ? "NT ON" : "NT OFF");
    MSG(void (*)(id, void *, id, unsigned long))(uiButton, selReg("setTitle:forState:"), str, 0);
}
static void onToggle(void *self, void *cmd, void *sender) {
    (void)self; (void)cmd; (void)sender;
    enabled = !enabled;
    if (cfSet && cfCurApp && keyStr && cfTrue && cfFalse) { cfSet(keyStr, enabled ? *cfTrue : *cfFalse, *cfCurApp); cfSync(*cfCurApp); }
    setTitleNT();
}
static void ui_tick(void) {
    if (!objcMsg || !getClass || !selReg) return;
    if (tick == 200 && !uiButton) {            // ~4 s après le lancement : l'interface existe
        id app = MSG(id (*)(id, void *))(getClass("UIApplication"), selReg("sharedApplication"));
        uiWin = MSG(id (*)(id, void *))(app, selReg("keyWindow"));
        if (!uiWin) { id w = MSG(id (*)(id, void *))(app, selReg("windows")); uiWin = MSG(id (*)(id, void *))(w, selReg("firstObject")); }
        if (!uiWin) { tick = 100; return; }   // on réessaie plus tard
        Rect sb = MSG(Rect (*)(id, void *))(MSG(id (*)(id, void *))(getClass("UIScreen"), selReg("mainScreen")), selReg("bounds"));
        uiButton = MSG(id (*)(id, void *, long))(getClass("UIButton"), selReg("buttonWithType:"), 0);
        MSG(void (*)(id, void *, Rect))(uiButton, selReg("setFrame:"), (Rect){ 10, sb.h - 96, 84, 32 });
        id bg = MSG(id (*)(id, void *, double, double, double, double))(getClass("UIColor"), selReg("colorWithRed:green:blue:alpha:"), 0, 0, 0, 0.55);
        MSG(void (*)(id, void *, id))(uiButton, selReg("setBackgroundColor:"), bg);
        id white = MSG(id (*)(id, void *))(getClass("UIColor"), selReg("whiteColor"));
        MSG(void (*)(id, void *, id, unsigned long))(uiButton, selReg("setTitleColor:forState:"), white, 0);
        id layer = MSG(id (*)(id, void *))(uiButton, selReg("layer"));
        MSG(void (*)(id, void *, double))(layer, selReg("setCornerRadius:"), 8.0);
        void *cls = allocPair(getClass("NSObject"), "TojokyNTTarget", 0);
        if (cls) { addMethod(cls, selReg("toggle:"), (void *)onToggle, "v@:@"); regPair(cls); }
        else cls = getClass("TojokyNTTarget");
        id tgt = MSG(id (*)(id, void *))(MSG(id (*)(id, void *))(cls, selReg("alloc")), selReg("init"));
        MSG(void (*)(id, void *, id, void *, unsigned long))(uiButton, selReg("addTarget:action:forControlEvents:"), tgt, selReg("toggle:"), 64);
        MSG(void (*)(id, void *, id))(uiWin, selReg("addSubview:"), uiButton);
        setTitleNT();
    } else if (uiButton && (tick % 100) == 0) {
        MSG(void (*)(id, void *, id))(uiWin, selReg("bringSubviewToFront:"), uiButton);
        setTitleNT();
    }
}

// ---- HandleNewTouch (port fidèle de Cosmic) -------------------------------------------------
static int   hasTriggered = 0, lastDir = NONE, lastFrame = -1, wasEnabled = 1;
static V2    lastPos, lastSwipeEnd, anchor;
#define ANCHOR_MIN 35.f   /* déplacement (px) qui valide aussi un mouvement lent / écran 120 Hz */

static void *newSwipe(void) {
    void *klass = *(void **)(base + RVA_SWIPE_KLASS);
    if (!klass) return NULL;
    void *o = ObjNew(klass);
    if (o) SwipeCtor(o, NULL);
    return o;
}
static void startSwipe(uint8_t *self, float x, float y) {
    void *sw = newSwipe();
    if (!sw) return;
    *(void **)(self + OFF_CURSWIPE) = sw;
    float *st = (float *)((uint8_t *)sw + 0x10);       // start (x,y,z)
    st[0] = x; st[1] = y; st[2] = 0;
    *(float *)((uint8_t *)sw + 0x28) = GetTime(NULL, NULL);
    lastPos.x = x; lastPos.y = y; anchor = lastPos;
    hasTriggered = 0; lastDir = NONE;
}
static void trackSwipe(void *self, void *sw, V2 pos) {
    V2 prev = lastPos; lastPos = pos;
    float *en = (float *)((uint8_t *)sw + 0x1C);       // end (x,y,z)
    en[0] = pos.x; en[1] = pos.y; en[2] = 0;
    *(float *)((uint8_t *)sw + 0x2C) = GetTime(NULL, NULL);
    float dx = pos.x - prev.x, dy = pos.y - prev.y;
    float ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int d = NONE;
    if (ax > ay + 15.f)      d = dx > 0 ? RIGHT : LEFT;
    else if (ay > ax + 15.f) d = dy <= 0 ? DOWN : UP;
    if (d == NONE) {                                   // mouvement lent : on regarde depuis le dernier point d'ancrage
        float bx = pos.x - anchor.x, by = pos.y - anchor.y;
        float bax = bx < 0 ? -bx : bx, bay = by < 0 ? -by : by;
        if (bax >= ANCHOR_MIN && bax > bay + 15.f)      d = bx > 0 ? RIGHT : LEFT;
        else if (bay >= ANCHOR_MIN && bay > bax + 15.f) d = by <= 0 ? DOWN : UP;
    }
    if (d != NONE) {
        anchor = pos;                                  // nouveau point de départ pour le mouvement suivant
        if (d != lastDir) {                            // jamais 2 fois la même direction d'affilée
            Convert(self, sw, d, NULL);
            hasTriggered = 1; lastDir = d; lastSwipeEnd = pos;
        }
    }
}
static void endSwipe(void *self, uint8_t *o) {
    void *sw = *(void **)(o + OFF_CURSWIPE);
    if (sw) {
        if (!hasTriggered) {
            int d = Analyze(self, sw, NULL);
            if (d != NONE) Convert(self, sw, d, NULL); else HandleTap(self, NULL);
        }
        *(void **)(o + OFF_CURSWIPE) = NULL;
    }
    hasTriggered = 0; lastDir = NONE;
}

static void run(void *self, const void *mi, void (*orig)(void *, const void *)) {
    if ((tick++ % 50) == 0) refresh();
    ui_tick();
    uint8_t *o = (uint8_t *)self;

    if (!enabled) { wasEnabled = 0; orig(self, mi); return; }
    if (!wasEnabled) { wasEnabled = 1; *(void **)(o + OFF_CURSWIPE) = NULL; hasTriggered = 0; lastDir = NONE; }
    if (!*(volatile uint8_t *)(base + RVA_INIT_FLAG) || !*(volatile uint8_t *)(base + RVA_INIT_FLAG2)) {
        orig(self, mi); return;               // le jeu finit son initialisation
    }
    // mêmes conditions que le FixedUpdate d'origine (menus, pause, entrées bloquées...)
    if (!o[0x30]) { *(void **)(o + OFF_CURSWIPE) = NULL; return; }          // _isEnabled
    uint8_t *inst = (uint8_t *)GetInstance(*(void **)(base + RVA_INST_KLASS));
    if (!inst) { orig(self, mi); return; }
    if (inst[0x170]) {
        void *prop = *(void **)(inst + 0xA8);
        if (!prop) return;
        if (!GetValue(prop, *(void **)(base + RVA_MI_GETVALUE))) { *(void **)(o + OFF_CURSWIPE) = NULL; return; }
    }

    int fc = FrameCount(NULL, NULL);                    // une seule fois par image
    if (fc == lastFrame) return;
    lastFrame = fc;
    *(int *)(o + 0x68) = fc;                            // _lastInputFrame : le jeu d'origine ne retraitera pas cette image

    if (TouchCount(NULL, NULL) >= 1) {                  // --- doigt(s) à l'écran : on suit touches[0]
        uint8_t *arr = (uint8_t *)GetTouches(NULL, NULL);
        if (!arr || *(int *)(arr + 0x18) == 0) return;
        uint8_t touch[0x44]; memcpy(touch, arr + 0x20, sizeof touch);
        V2 pos = TouchPos(touch, NULL);
        int phase = TouchPhase(touch, NULL);
        void *sw = *(void **)(o + OFF_CURSWIPE);
        if (sw) {
            trackSwipe(self, sw, pos);
            if (phase == 3 || phase == 4) endSwipe(self, o);   // Ended / Canceled
        } else {
            startSwipe(o, pos.x, pos.y);
        }
        return;
    }
    if (MouseDown(NULL, 0, NULL)) {                     // --- souris (éditeur / simulation)
        V3 p = MousePos(NULL, NULL); startSwipe(o, p.x, p.y); return;
    }
    void *sw = *(void **)(o + OFF_CURSWIPE);
    if (MouseHeld(NULL, 0, NULL) && sw) {
        V3 p = MousePos(NULL, NULL); V2 q = { p.x, p.y }; trackSwipe(self, sw, q); return;
    }
    if (MouseUp(NULL, 0, NULL)) endSwipe(self, o);
}

// Le jeu appelle HandleControls par DEUX chemins : FixedUpdate (direct) et Update (via ProcessKeyCode).
// On remplace les deux, sinon le jeu d'origine traite le même doigt en parallèle => swipes doublés.
static void my_FixedUpdate(void *self, const void *mi) { run(self, mi, orig_FixedUpdate); }
static void my_Update(void *self, const void *mi)      { run(self, mi, orig_Update); }

__attribute__((constructor)) static void init(void) {
    base = (uintptr_t)_dyld_get_image_header(0);
    orig_FixedUpdate = (void *)(base + RVA_FIXEDUPDATE);
    orig_Update      = (void *)(base + RVA_UPDATE);
    Convert    = (void *)(base + RVA_CONVERT);
    Analyze    = (void *)(base + RVA_ANALYZE);
    HandleTap  = (void *)(base + RVA_TAP);
    SwipeCtor  = (void *)(base + RVA_SWIPE_CTOR);
    ObjNew     = (void *)(base + RVA_OBJNEW);
    GetInstance = (void *)(base + RVA_GETINSTANCE);
    GetValue   = (void *)(base + RVA_GETVALUE);
    MouseHeld  = (void *)(base + RVA_MOUSE);
    MouseDown  = (void *)(base + RVA_MOUSE_DOWN);
    MouseUp    = (void *)(base + RVA_MOUSE_UP);
    MousePos   = (void *)(base + RVA_MOUSE_POS);
    TouchCount = (void *)(base + RVA_TOUCHCOUNT);
    GetTouches = (void *)(base + RVA_TOUCHES);
    TouchPos   = (void *)(base + RVA_TOUCHPOS);
    TouchPhase = (void *)(base + RVA_TOUCHPHASE);
    GetTime    = (void *)(base + RVA_TIME);
    FrameCount = (void *)(base + RVA_FRAMECOUNT);

    void *cf = dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", RTLD_NOW);
    if (cf) {
        cfMake    = dlsym(cf, "CFStringCreateWithCString");
        cfGetBool = dlsym(cf, "CFPreferencesGetAppBooleanValue");
        cfSync    = dlsym(cf, "CFPreferencesAppSynchronize");
        cfCurApp  = dlsym(cf, "kCFPreferencesCurrentApplication");
        cfSet     = dlsym(cf, "CFPreferencesSetAppValue");
        cfTrue    = dlsym(cf, "kCFBooleanTrue");
        cfFalse   = dlsym(cf, "kCFBooleanFalse");
        if (cfMake) keyStr = cfMake(NULL, "newtouch_enabled", 0x08000100);
    }
#ifndef TOUCHMOD_NOUI
    objcMsg   = (void *)dlsym(RTLD_DEFAULT, "objc_msgSend");
    getClass  = dlsym(RTLD_DEFAULT, "objc_getClass");
    selReg    = dlsym(RTLD_DEFAULT, "sel_registerName");
    allocPair = dlsym(RTLD_DEFAULT, "objc_allocateClassPair");
    regPair   = dlsym(RTLD_DEFAULT, "objc_registerClassPair");
    addMethod = dlsym(RTLD_DEFAULT, "class_addMethod");
#endif

#ifdef TOUCHMOD_NOHOOK
    return;
#endif
    unsigned long size = 0;
    const char *segs[] = { "__DATA", "__DATA_CONST" };
    for (int s = 0; s < 2; s++) {
        uint8_t *start = getsegmentdata((const struct mach_header_64 *)base, segs[s], &size);
        if (!start) continue;
        if (s == 1) mprotect((void *)((uintptr_t)start & ~0x3FFFUL), (size + 0x3FFF) & ~0x3FFFUL, PROT_READ | PROT_WRITE);
        for (uintptr_t *p = (uintptr_t *)start; p < (uintptr_t *)(start + size); p++)
            if (*p == (uintptr_t)orig_FixedUpdate) *p = (uintptr_t)my_FixedUpdate;
            else if (*p == (uintptr_t)orig_Update) *p = (uintptr_t)my_Update;
    }
}
