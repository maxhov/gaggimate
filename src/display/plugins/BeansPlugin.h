#ifndef BEANSPLUGIN_H
#define BEANSPLUGIN_H

#include <ArduinoJson.h>
#include <atomic>
#include <display/core/BeanBook.h>
#include <display/core/Event.h>
#include <display/core/Plugin.h>

class WebSocketHandler;

// Links the bags of beans to the machine: the selected recipe changes the loaded profile, every shot remembers its recipe,
// and a review of that shot changes the recipe.
class BeansPlugin : public Plugin {
  public:
    enum class Prompt { NONE, REVIEW, GRIND };
    struct Reviewed {
        const char *error = nullptr;
        BeanBook::Result result;
    };

    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override {}

    BeanBook &getBook() { return book; }
    // False when the bag, the drink or its profile is gone. An empty selection stops using beans.
    bool select(const BeanBook::Selection &recipe);
    // Back to the last recipe that was in use. False when there is none to go back to.
    bool selectRecent();
    Reviewed review(uint32_t shot, learning::Taste taste, learning::Strength strength);
    bool undo(const BeanBook::Selection &recipe);
    bool grindDone(const BeanBook::Selection &recipe);
    // Saves what was adjusted on the machine to the recipe. False when the profile is not from a recipe.
    bool saveAdjusted(const Profile &profile);

    // What the display should ask on the Brew screen, and that it should not ask again before the next wake-up.
    Prompt nextPrompt();
    void snooze(Prompt prompt);

  private:
    struct Shot {
        BeanBook::Selection recipe;
        uint32_t rev = 0; // 0 = adjusted by hand for this shot, so it says nothing about the recipe
    };
    void apply(Profile &profile);
    void reload();
    void onProfileSelect(const String &id);
    void onBrewStart();
    void onShotSaved(Event const &event);
    void registerWsHandlers(WebSocketHandler *ws);
    void writeState(JsonDocument &doc) const;

    Controller *controller = nullptr;
    BeanBook book;
    std::mutex mutex;                  // guards the members below
    BeanBook::Selection appliedRecipe; // what is in the loaded profile; empty = the profile as it is
    BeanDrink appliedDrink;
    float appliedTemperature = 0;
    float appliedDose = 0;
    float appliedVolume = 0;
    float appliedDuration = 0;
    Shot running;
    Shot ended;                   // waits until its log is written
    std::atomic<int> lastMode{0}; // MODE_STANDBY
    std::atomic<bool> reviewSnoozed{false};
    std::atomic<bool> grindSnoozed{false};
};

extern BeansPlugin Beans;

#endif // BEANSPLUGIN_H
