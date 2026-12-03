// ===== DÉCOMPILÉ (reconstruit depuis le code ARM64) =====
// Source : SYBO.Subway.Inputs.InputManager.HandleNewTouch()  — Cosmic_crossroads_by_SG (UnityFramework, offset 0x16F7948)
// Ce n'est pas le code d'origine du jeu (compilé en natif par IL2CPP) mais sa reconstruction fidèle.
// FixedUpdate() fait : if (UseNewTouch) HandleNewTouch(); else HandleControls();

public void HandleNewTouch()
{
    int frame = Time.frameCount;
    if (frame == _lastInputFrame) return;          // une seule fois par image
    _lastInputFrame = frame;
    HandleKeyboardControls();

    if (Input.touchCount >= 1)                      // ---- doigt à l'écran : on suit touches[0]
    {
        Touch t = Input.touches[0];
        Vector2 pos = t.position;
        if (_currentSwipe != null)
        {
            Track(pos);
            if (t.phase == TouchPhase.Ended || t.phase == TouchPhase.Canceled) EndTouch();
        }
        else StartSwipe(pos);
        return;
    }
    if (Input.GetMouseButtonDown(0)) { StartSwipe(Input.mousePosition); return; }      // ---- souris
    if (Input.GetMouseButton(0) && _currentSwipe != null) { Track(Input.mousePosition); return; }
    if (Input.GetMouseButtonUp(0)) EndTouch();
}

void StartSwipe(Vector2 pos)
{
    _currentSwipe = new Swipe { start = pos, startTime = Time.time };
    _lastPosition = pos;
    _hasTriggeredSwipe = false;
    _lastSwipeDir = SwipeDir.None;
}

void Track(Vector2 pos)
{
    Vector2 prev = _lastPosition; _lastPosition = pos;
    _currentSwipe.end = pos; _currentSwipe.endTime = Time.time;
    float dx = pos.x - prev.x, dy = pos.y - prev.y;
    SwipeDir dir = SwipeDir.None;
    if (Mathf.Abs(dx) > Mathf.Abs(dy) + 15f)      dir = dx > 0 ? SwipeDir.Right : SwipeDir.Left;   // DIRECTION_TOLERANCE = 15
    else if (Mathf.Abs(dy) > Mathf.Abs(dx) + 15f) dir = dy > 0 ? SwipeDir.Up    : SwipeDir.Down;
    if (dir != SwipeDir.None && dir != _lastSwipeDir)      // jamais 2 fois la même direction d'affilée
    {
        ConvertSwipeToInputEventAndRaise(_currentSwipe, dir);
        _hasTriggeredSwipe = true; _lastSwipeDir = dir; _lastSwipeEndPosition = pos;
    }
}

void EndTouch()
{
    if (_currentSwipe != null)
    {
        if (!_hasTriggeredSwipe && AnalyzeSwipe() == SwipeDir.None) HandleTap();   // aucun swipe parti : tap ou swipe classique
        _currentSwipe = null;
    }
    _hasTriggeredSwipe = false;
    _lastSwipeDir = SwipeDir.None;
}
