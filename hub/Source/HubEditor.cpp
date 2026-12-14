#include "HubEditor.h"

namespace hub
{
using namespace look;

static juce::String upper (juce::String s) { return s.toUpperCase(); }
static juce::String utf8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

// =============================== card ===============================
InstrumentCard::InstrumentCard (HubEditor& o, const Instrument& i) : info (i), owner (o)
{
    primary.setStyle (Pill::Style::primary);
    primary.setAccent (info.accent);
    for (auto* b : { &primary, &secondary, &daw })
        addAndMakeVisible (*b);
    daw.setTextSize (10.0f);
    daw.setTooltip ("Also update the separate copy your DAW loads directly (runs the instrument's installer)");

    primary.onClick = [this]
    {
        if (installed) owner.openInstrument (info.id);
        else           owner.installInstrument (info.id);
    };
    secondary.onClick = [this] { owner.installInstrument (info.id); };
    daw.onClick = [this] { owner.installDawCopy (info.id); };
    refresh();
}

void InstrumentCard::refresh()
{
    auto& p = owner.proc;
    auto best = p.library->best (info);
    auto rel = p.updates->releaseFor (info.tagPrefix);
    auto job = p.library->job (info.id);
    auto dawJob = p.library->job (info.id + ":setup");

    installed = best.valid();
    loaded = p.currentId() == info.id && p.instrument() != nullptr;
    const bool newer = rel.valid() && rel.zipUrl.isNotEmpty() && (! installed || best.dawCopy || rel.build > best.build);

    progress = -1.0f;
    jobText = {};
    if (job != nullptr && job->state == 0)            { progress = job->progress; jobText = job->getMessage(); }
    else if (dawJob != nullptr && dawJob->state == 0) { progress = dawJob->progress; jobText = dawJob->getMessage(); }

    // status line
    statusColour = muted;
    if (! installed)
        status = rel.valid() ? utf8 ("NOT INSTALLED \xc2\xb7 BUILD ") + juce::String (rel.build) + " AVAILABLE" : juce::String ("NOT RELEASED YET");
    else if (newer)
    {
        status = upper (best.label()) + utf8 ("  \xe2\x86\x92  UPDATE: BUILD ") + juce::String (rel.build);
        statusColour = info.accent;
    }
    else
        status = upper (best.label()) + (rel.valid() ? utf8 ("  \xc2\xb7  UP TO DATE") : juce::String());
    if (job != nullptr && job->state == 2)
    {
        status = upper (job->getMessage());
        statusColour = red;
    }

    primary.setButtonText (installed ? (loaded ? "LOADED" : "OPEN") : "INSTALL");
    const bool canInstall = rel.valid() && rel.zipUrl.isNotEmpty();
    primary.setEnabled (installed || canInstall);
    secondary.setButtonText (installed ? (best.dawCopy ? "INSTALL IN HUB" : "UPDATE") : "");
    secondary.setVisible (installed && newer);

   #if JUCE_WINDOWS
    daw.setVisible (rel.setupUrl.isNotEmpty());
   #else
    daw.setVisible (false);
   #endif
    auto dc = p.library->dawCopy (info);
    daw.setButtonText (dc.valid() ? "UPDATE DAW COPY" : "INSTALL IN DAW TOO");

    const bool busy = progress >= 0.0f;
    primary.setVisible (! busy && (installed || canInstall));
    if (busy) { secondary.setVisible (false); daw.setVisible (false); }
    repaint();
}

void InstrumentCard::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const auto ac = info.accent;

    g.setGradientFill (juce::ColourGradient (panel2, r.getTopLeft(), panel.darker (0.25f), r.getBottomLeft(), false));
    g.fillRoundedRectangle (r, 14.0f);

    // art band
    auto art = r.withHeight (118.0f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clip;
        clip.addRoundedRectangle (art.getX(), art.getY(), art.getWidth(), art.getHeight(), 14.0f, 14.0f, true, true, false, false);
        g.reduceClipRegion (clip);
        g.setColour (well);
        g.fillRect (art);
        g.setGradientFill (juce::ColourGradient (ac.withAlpha (0.42f), art.getX() + art.getWidth() * 0.22f, art.getY() - 10.0f,
                                                 ac.withAlpha (0.0f), art.getX() + art.getWidth() * 0.95f, art.getBottom() + 30.0f, true));
        g.fillRect (art);
        // thin lines like light through glass
        g.setColour (ac.withAlpha (0.10f));
        for (int k = 0; k < 7; ++k)
        {
            float x = art.getRight() - 30.0f - (float) k * 22.0f;
            g.drawLine (x, art.getY(), x - 70.0f, art.getBottom(), 1.0f);
        }
        drawGem (g, juce::Rectangle<float> (art.getRight() - 64.0f, art.getY() + 22.0f, 38.0f, 40.0f), 0.5f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (art.withTop (art.getBottom() - 1.0f));
    }
    g.setColour (ac);
    g.setFont (font (10.0f, true, 0.28f));
    g.drawText (info.kind, art.reduced (20.0f, 0).withTop (art.getBottom() - 64.0f).withHeight (14.0f), juce::Justification::left);
    g.setColour (text);
    g.setFont (font (25.0f, true, 0.02f));
    g.drawText (info.name, art.reduced (20.0f, 0).withTop (art.getBottom() - 48.0f).withHeight (34.0f), juce::Justification::left, true);

    // body
    auto body = r.withTop (art.getBottom() + 14.0f).reduced (20.0f, 0);
    g.setColour (muted);
    g.setFont (font (14.0f));
    g.drawFittedText (info.description, body.withHeight (58.0f).toNearestInt(), juce::Justification::topLeft, 3, 1.0f);

    g.setColour (statusColour);
    g.setFont (font (10.0f, true, 0.14f));
    g.drawText (status, body.withTop (body.getY() + 66.0f).withHeight (14.0f), juce::Justification::left, true);

    if (progress >= 0.0f)
    {
        auto bar = juce::Rectangle<float> (body.getX(), r.getBottom() - 42.0f, body.getWidth(), 6.0f);
        g.setColour (well);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (ac);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * progress)), 3.0f);
        g.setColour (muted);
        g.setFont (font (11.0f));
        g.drawText (jobText + (progress > 0.0f && progress < 1.0f ? "  " + juce::String (juce::roundToInt (progress * 100.0f)) + "%" : juce::String()),
                    bar.translated (0, 12.0f).withHeight (16.0f), juce::Justification::left, true);
    }

    g.setColour (loaded ? ac.withAlpha (0.85f) : juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (r, 14.0f, loaded ? 1.5f : 1.0f);
}

void InstrumentCard::resized()
{
    auto r = getLocalBounds().reduced (20, 0);
    auto row = r.removeFromBottom (56).withHeight (38);
    primary.setBounds (row.removeFromLeft (110));
    row.removeFromLeft (8);
    secondary.setBounds (row.removeFromLeft (124));
    daw.setBounds (row.withTrimmedLeft (4));
}

void InstrumentCard::mouseUp (const juce::MouseEvent& e)
{
    if (installed && e.mouseWasClicked() && e.getNumberOfClicks() >= 1 && e.y < 118)
        owner.openInstrument (info.id);
}

// =============================== library ===============================
LibraryView::LibraryView (HubEditor& o) : owner (o)
{
    addAndMakeVisible (check);
    addAndMakeVisible (addFile);
    check.onClick = [this] { owner.proc.updates->checkNow(); refresh(); };
    addFile.onClick = [this] { owner.addFromFile(); };
    addFile.setTooltip ("Install an instrument from a .zip or .vst3 you downloaded yourself");
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    viewport.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, juce::Colours::white.withAlpha (0.14f));
    addAndMakeVisible (viewport);
}

void LibraryView::rebuild (const juce::Array<Instrument>& cat)
{
    juce::StringArray newIds;
    for (auto& i : cat) newIds.add (i.id + "|" + i.name + "|" + i.description + "|" + i.kind);
    if (newIds == ids) { refresh(); return; }
    ids = newIds;
    cards.clear();
    for (auto& i : cat)
        content.addAndMakeVisible (cards.add (new InstrumentCard (owner, i)));
    resized();
}

void LibraryView::refresh()
{
    for (auto* c : cards) c->refresh();
    check.setEnabled (owner.proc.updates->state() != UpdateService::State::checking);
    repaint();
}

void LibraryView::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    auto r = getLocalBounds().reduced (28, 0);
    g.setColour (text);
    g.setFont (font (13.0f, true, 0.32f));
    g.drawText ("LIBRARY", r.getX(), 26, 200, 20, juce::Justification::left);
    g.setColour (dim);
    g.setFont (font (11.0f, true, 0.12f));
    g.drawText (juce::String (cards.size()) + " INSTRUMENTS", r.getX() + 112, 26, 160, 20, juce::Justification::left);

    auto status = owner.proc.updates->statusText();
    g.setColour (owner.proc.updates->state() == UpdateService::State::failed ? red : muted);
    g.setFont (font (12.0f));
    g.drawText (status, r.getX(), 50, r.getWidth() - 330, 18, juce::Justification::left, true);
    if (note.isNotEmpty())
    {
        g.setColour (noteColour);
        g.drawText (note, r.getX(), 68, r.getWidth(), 18, juce::Justification::left, true);
    }
}

void LibraryView::resized()
{
    auto r = getLocalBounds();
    auto head = r.removeFromTop (94).reduced (28, 0);
    addFile.setBounds (head.getRight() - 140, 24, 140, 34);
    check.setBounds (head.getRight() - 140 - 10 - 170, 24, 170, 34);

    viewport.setBounds (r);
    const int pad = 28, gap = 18;
    const int avail = juce::jmax (300, r.getWidth() - pad * 2);
    const int cols = juce::jlimit (1, 4, (avail + gap) / (300 + gap));
    const int cw = (avail - gap * (cols - 1)) / cols, ch = 296;
    for (int k = 0; k < cards.size(); ++k)
        cards[k]->setBounds (pad + (k % cols) * (cw + gap), 4 + (k / cols) * (ch + gap), cw, ch);
    const int rows = (cards.size() + cols - 1) / cols;
    content.setSize (r.getWidth() - (rows * (ch + gap) + 24 > r.getHeight() ? 8 : 0), rows * (ch + gap) + 24);
}

// =============================== editor ===============================
HubEditor::HubEditor (HubProcessor& p) : AudioProcessorEditor (p), proc (p), library (*this)
{
    setOpaque (true);
    addAndMakeVisible (library);
    for (auto* b : { &libraryBtn, &hubUpdate, &slotPill })
        addChildComponent (*b);
    libraryBtn.setVisible (true);
    libraryBtn.onClick = [this] { showLibrary (! proc.showLibrary); };
    slotPill.onClick   = [this] { showLibrary (! proc.showLibrary); };
    hubUpdate.onClick  = [this]
    {
        auto rel = proc.updates->hubRelease();
        if (rel.setupUrl.isNotEmpty())
            proc.library->startInstaller ("hub", "Obsidian Hub", rel.setupUrl, rel.setupSha);
        flash ("Downloading the Obsidian Hub installer...");
    };
    hubUpdate.setTooltip ("A newer Obsidian Hub is out. Downloads and runs its installer.");

    proc.addChangeListener (this);
    proc.updates->addChangeListener (this);
    proc.library->addChangeListener (this);

    library.rebuild (proc.updates->catalog());
    setResizable (true, true);
    setResizeLimits (720, 480, 2600, 1700);
    setSize (1040, 680);
    syncInnerEditor();
    refreshTop();

    proc.updates->checkIfStale (30);
    if (proc.missingInstrument().isNotEmpty())
    {
        auto cat = proc.updates->catalog();
        auto* ins = findInstrument (cat, proc.missingInstrument());
        library.note = "This project uses " + (ins ? ins->name : proc.missingInstrument()) + ", which isn't installed here. Install it and the project's sound comes back.";
        library.noteColour = cream;
    }
    startTimerHz (10);
}

HubEditor::~HubEditor()
{
    stopTimer();
    proc.removeChangeListener (this);
    proc.updates->removeChangeListener (this);
    proc.library->removeChangeListener (this);
    if (innerEd != nullptr)
        innerEd->removeComponentListener (this);
    innerEd.reset();
}

void HubEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    auto bar = getLocalBounds().removeFromTop (top).toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1a1a1d), 0, 0, juce::Colour (0xff121214), 0, (float) top, false));
    g.fillRect (bar);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillRect (bar.withTop (bar.getBottom() - 1.0f));

    drawGem (g, { 24.0f, 16.0f, 20.0f, 21.0f });
    g.setColour (text);
    g.setFont (font (14.0f, true, 0.32f));
    g.drawText ("OBSIDIAN", 56, 0, 120, top, juce::Justification::left);
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.fillRect (178.0f, 18.0f, 1.0f, 18.0f);
    g.setColour (juce::Colour (0xffb9b4a8));
    g.setFont (font (14.0f, false, 0.42f));
    g.drawText ("HUB", 192, 0, 80, top, juce::Justification::left);

    // the slot, in the middle
    auto pill = slotPill.getBounds().toFloat();
    if (slotPill.isVisible())
    {
        g.setColour (well);
        g.fillRoundedRectangle (pill, 9.0f);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawRoundedRectangle (pill.reduced (0.5f), 9.0f, 1.0f);
        auto info = proc.currentInfo();
        auto& cur = proc.currentInstall();
        g.setColour (info.accent);
        g.fillEllipse (pill.getX() + 14.0f, pill.getCentreY() - 3.0f, 6.0f, 6.0f);
        g.setColour (text);
        g.setFont (font (11.0f, true, 0.18f));
        auto inner = pill.reduced (30.0f, 0).toNearestInt();
        auto nameW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (11.0f, true, 0.18f), upper (info.name))) + 4;
        g.drawText (upper (info.name), inner.removeFromLeft (nameW), juce::Justification::centredLeft);
        g.setColour (muted);
        g.setFont (font (10.0f, true, 0.12f));
        g.drawText (upper (cur.label()), inner.withTrimmedLeft (10), juce::Justification::centredLeft, true);
    }

    g.setColour (dim);
    g.setFont (font (10.0f, true, 0.16f));
    g.drawText ("V" OBS_HUB_VERSION, getWidth() - 74, 0, 52, top, juce::Justification::right);

    if (flashText.isNotEmpty() && juce::Time::currentTimeMillis() < flashUntil)
    {
        auto r = juce::Rectangle<float> (0, 0, juce::jmin (640.0f, (float) getWidth() - 40.0f), 36.0f)
                     .withCentre ({ getWidth() * 0.5f, (float) getHeight() - 34.0f });
        g.setColour (juce::Colour (0xf0151518));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (flashError ? red : cream.withAlpha (0.5f));
        g.drawRoundedRectangle (r, 10.0f, 1.0f);
        g.setColour (flashError ? red : text);
        g.setFont (font (13.0f));
        g.drawText (flashText, r.reduced (14, 0), juce::Justification::centred, true);
    }
}

void HubEditor::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (top);
    auto right = bar.withTrimmedRight (86);
    const int lw = proc.instrument() != nullptr && proc.showLibrary ? 220 : 110;
    libraryBtn.setBounds (right.getRight() - lw, 11, lw, 32);
    hubUpdate.setBounds (libraryBtn.getX() - 10 - 130, 11, 130, 32);
    const int pw = juce::jmin (420, getWidth() - 640);
    slotPill.setBounds ((getWidth() - pw) / 2, 12, pw, 30);
    slotPill.setVisible (proc.instrument() != nullptr && pw > 160);

    library.setBounds (r);
    if (innerEd != nullptr)
    {
        if (innerEd->isResizable())
        {
            const juce::ScopedValueSetter<bool> s (syncing, true);
            innerEd->setBounds (r);
        }
        else
            innerEd->setTopLeftPosition (r.getX() + juce::jmax (0, (r.getWidth() - innerEd->getWidth()) / 2), r.getY());
    }
}

void HubEditor::refreshTop()
{
    const bool has = proc.instrument() != nullptr;
    library.setVisible (proc.showLibrary || ! has);
    if (innerEd != nullptr)
        innerEd->setVisible (! library.isVisible());
    libraryBtn.setVisible (has || ! proc.showLibrary);
    libraryBtn.setButtonText (has && proc.showLibrary ? "BACK TO " + upper (proc.currentInfo().name) : juce::String ("LIBRARY"));

    auto rel = proc.updates->hubRelease();
    auto job = proc.library->job ("hub");
    hubUpdate.setVisible (rel.valid() && rel.setupUrl.isNotEmpty() && rel.build > OBS_HUB_BUILD && (job == nullptr || job->state == 2));
    if (hubUpdate.isVisible())
        hubUpdate.setButtonText ("UPDATE HUB");
    resized();
    repaint();
}

void HubEditor::showLibrary (bool show)
{
    proc.showLibrary = show && true;
    if (! show && proc.instrument() == nullptr)
        proc.showLibrary = true;
    library.refresh();
    refreshTop();
    if (! proc.showLibrary)
        fitToInner();
}

void HubEditor::syncInnerEditor()
{
    auto* inst = proc.instrument();
    if (innerEd != nullptr && (proc.isSwapping() || inst == nullptr || &innerEd->processor != inst))
    {
        innerEd->removeComponentListener (this);
        innerEd.reset();
    }
    if (innerEd == nullptr && inst != nullptr && ! proc.isSwapping())
    {
        if (inst->hasEditor())
            innerEd.reset (inst->createEditorIfNeeded());
        if (innerEd != nullptr)
        {
            addChildComponent (*innerEd);
            innerEd->addComponentListener (this);
            fitToInner();
        }
    }
    refreshTop();
}

void HubEditor::fitToInner()
{
    if (innerEd == nullptr || proc.showLibrary)
        return;
    const juce::ScopedValueSetter<bool> s (syncing, true);
    setSize (juce::jmax (720, innerEd->getWidth()), juce::jmax (480, innerEd->getHeight() + top));
    resized();
}

void HubEditor::componentMovedOrResized (juce::Component& c, bool, bool wasResized)
{
    if (wasResized && &c == innerEd.get() && ! syncing && ! proc.showLibrary)
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<HubEditor> (this)] { if (sp) sp->fitToInner(); });
}

void HubEditor::changeListenerCallback (juce::ChangeBroadcaster* b)
{
    if (b == &proc)
        syncInnerEditor();
    if (b == &proc.updates.get())
        library.rebuild (proc.updates->catalog());
    handleFinishedJobs();
    library.refresh();
    refreshTop();
}

void HubEditor::timerCallback()
{
    bool busy = false;
    for (auto* c : library.cards)
        if (auto j = proc.library->job (c->info.id); j != nullptr && j->state == 0) busy = true;
    if (busy) library.refresh();
    if (flashUntil != 0 && juce::Time::currentTimeMillis() > flashUntil)
    {
        flashUntil = 0;
        repaint();
    }
}

void HubEditor::handleFinishedJobs()
{
    auto check = [this] (const juce::String& key)
    {
        auto j = proc.library->job (key);
        if (j == nullptr || j->state == 0 || handled.count (j) != 0)
            return;
        handled.insert (j);
        if (j->state == 2)
        {
            flash (j->title + ": " + j->getMessage(), true);
            return;
        }
        if (j->kind == Library::Job::Kind::installer)
        {
            flash (j->getMessage());
            return;
        }
        // an instrument finished installing
        juce::String err;
        if (proc.instrument() != nullptr && proc.currentId() == key && j->result.build > proc.currentInstall().build)
        {
            if (proc.reloadNewest (err)) flash (j->title + " updated to " + j->result.label() + ". Your sound is kept.");
            else                         flash (err, true);
        }
        else if (proc.missingInstrument() == key)
        {
            if (proc.loadMissing (err)) { library.note = {}; flash (j->title + " installed. The project's sound is back."); showLibrary (false); }
            else                        flash (err, true);
        }
        else if (proc.instrument() == nullptr)
        {
            if (proc.loadInstrument (key, err)) { flash (j->title + " installed."); showLibrary (false); }
            else                                flash (err, true);
        }
        else
            flash (j->title + " installed (" + j->result.label() + ").");
    };
    for (auto* c : library.cards)
    {
        check (c->info.id);
        check (c->info.id + ":setup");
    }
    check ("hub");
}

void HubEditor::openInstrument (const juce::String& id)
{
    if (proc.currentId() == id && proc.instrument() != nullptr)
    {
        showLibrary (false);
        return;
    }
    juce::String err;
    if (proc.missingInstrument() == id ? proc.loadMissing (err) : proc.loadInstrument (id, err))
        showLibrary (false);
    else
        flash (err, true);
}

void HubEditor::installInstrument (const juce::String& id)
{
    auto cat = proc.updates->catalog();
    auto* ins = findInstrument (cat, id);
    if (ins == nullptr) return;
    auto rel = proc.updates->releaseFor (ins->tagPrefix);
    if (! rel.valid() || rel.zipUrl.isEmpty())
    {
        flash (ins->name + " has no download yet", true);
        return;
    }
    proc.library->startInstall (*ins, rel);
    library.refresh();
}

void HubEditor::installDawCopy (const juce::String& id)
{
    auto cat = proc.updates->catalog();
    auto* ins = findInstrument (cat, id);
    if (ins == nullptr) return;
    auto rel = proc.updates->releaseFor (ins->tagPrefix);
    if (rel.setupUrl.isEmpty()) return;
    proc.library->startInstaller (id + ":setup", ins->name, rel.setupUrl, rel.setupSha);
    library.refresh();
}

void HubEditor::addFromFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose an Obsidian instrument (.zip or .vst3)", juce::File(), "*.zip;*.vst3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.exists()) return;
        auto cat = proc.updates->catalog();
        const Instrument* match = nullptr;
        if (f.hasFileExtension ("vst3"))
        {
            for (auto& i : cat) if (f.getFileName().equalsIgnoreCase (i.vst3Name)) match = &i;
        }
        else
        {
            juce::ZipFile z (f);
            for (int e = 0; e < z.getNumEntries() && match == nullptr; ++e)
                for (auto& i : cat)
                    if (z.getEntry (e)->filename.replaceCharacter ('\\', '/').containsIgnoreCase (i.vst3Name)) { match = &i; break; }
        }
        if (match == nullptr)
        {
            flash ("That isn't one of the Obsidian instruments", true);
            return;
        }
        juce::String err;
        auto r = proc.library->installFrom (f, *match, {}, err);
        if (! r.valid()) { flash (err, true); return; }
        flash (match->name + " added from file.");
        if (proc.currentId() == match->id) proc.reloadNewest (err);
        library.refresh();
    });
}

void HubEditor::flash (const juce::String& msg, bool error)
{
    flashText = msg;
    flashError = error;
    flashUntil = juce::Time::currentTimeMillis() + (error ? 7000 : 4500);
    repaint();
}
}
