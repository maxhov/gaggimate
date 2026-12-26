#ifndef BEANSCREENS_H
#define BEANSCREENS_H

#include <display/plugins/BeansPlugin.h>
#include <lvgl.h>
#include <vector>

class Controller;

// The switch between a profile and beans on the Brew screen, and choosing beans, the review and the grind advice drawn
// over it. Only used from the UI task.
class BeanScreens {
  public:
    explicit BeanScreens(Controller *controller) : controller(controller) {}

    // Call every UI loop. ready = the Brew screen is showing and nothing else asks for attention.
    // Returns true when the text on the Brew screen changed.
    bool update(bool ready);
    // False when there are no bags to choose from.
    bool openPicker();
    bool isOpen() const { return view != View::NONE; }
    void updateStopHint(bool chartMode);
    // Name of the bag in use, or nullptr. While a cleaning profile is selected the next brew is not coffee.
    const char *beanName() const;

  private:
    enum class View : uint8_t { NONE, PICKER, REVIEW, GRIND, MESSAGE };
    enum Action : uint8_t {
        NOTHING,
        PREVIOUS,
        NEXT,
        USE,
        CLOSE,
        LATER,
        DONE,
        UNDO,
        REVIEW_SHOT,
        TO_PROFILE,
        TO_BEANS,
        TASTE,                // + 0..2
        STRENGTH = TASTE + 3, // + 0..2
        DRINK = STRENGTH + 3, // + index
    };
    // What the Brew screen shows about the recipe in use.
    struct Current {
        String name;
        String drink;
        String recipe;
        String profileId;
        float yield = 0;
    };

    void refresh();
    void updateBrewLabels();
    void updateSwitch();
    void startReview();
    bool waitsForReview(const BeanBook::Selection &recipe) const;
    void open(View next);
    void close();
    void handle(uint8_t action);
    void showResult(const BeansPlugin::Reviewed &reviewed);

    void draw();
    void drawPicker();
    void drawReview();
    void drawGrind();
    void drawMessage();
    lv_obj_t *text(const String &value, const lv_font_t *font, lv_coord_t y, bool quiet = false, lv_coord_t width = 340);
    void title(const String &value);
    lv_obj_t *button(lv_obj_t *parent, const String &value, uint8_t action, lv_coord_t x, lv_coord_t y, lv_coord_t width,
                     lv_coord_t height, bool filled);
    lv_obj_t *symbol(const char *value, uint8_t action, lv_coord_t x, lv_coord_t y);
    static void onClick(lv_event_t *e);
    static void onGesture(lv_event_t *e);

    Controller *controller;
    lv_obj_t *host = nullptr; // the Brew screen everything here hangs on
    lv_obj_t *cover = nullptr;
    lv_obj_t *recipeLabel = nullptr;
    lv_obj_t *modeSwitch = nullptr;
    int switchLook = -1; // what it was drawn for
    bool hasBags = false;
    lv_obj_t *stopHost = nullptr;
    lv_obj_t *stopHint = nullptr;
    View view = View::NONE;
    bool redraw = false;
    uint8_t queued = NOTHING; // handled after LVGL is done with the tap
    uint32_t openedAt = 0;
    uint32_t lastPromptCheck = 0;
    uint32_t seenVersion = 0;
    int theme = -1;
    Current current;

    std::vector<Bean> bags; // Picker
    size_t page = 0;
    size_t drinkIndex = 0;
    int taste = -1; // Review
    int strength = -1;
    BeanBook::Pending reviewing;
    BeanBook::Selection recipe; // the one the open view is about
    String headline;            // Message
    String detail;
    bool canUndo = false;
};

#endif // BEANSCREENS_H
