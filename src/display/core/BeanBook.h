#ifndef BEANBOOK_H
#define BEANBOOK_H

#include <FS.h>
#include <atomic>
#include <display/models/bean.h>
#include <mutex>

constexpr size_t MAX_BEANS = 20;
constexpr uint8_t MAX_REVIEW_ASKS = 2; // after the shot, and once more after the next wake-up

// The bags of beans with their recipes: what is in use, what the reviews changed, and which shot still waits for one.
// Knows nothing about the machine. Every function may be called from any task.
class BeanBook {
  public:
    struct Selection {
        String bean;
        String drink;
        bool operator==(const Selection &other) const { return bean == other.bean && drink == other.drink; }
    };
    struct Pending {
        uint32_t shot = NO_SHOT;
        Selection recipe;
        uint8_t asks = 0;
    };
    // What a review did.
    struct Result {
        bool found = false;    // the recipe still exists
        bool outdated = false; // it changed since the shot, so the review only counts as a note
        bool failed = false;   // it could not be stored, so nothing changed and the review can be done again
        learning::Outcome outcome = learning::Outcome::KEEP;
        learning::Step step = learning::Step::NONE;
        learning::Values before;
        learning::Values after;
    };
    struct Review {
        uint32_t shot = 0;
        Selection recipe;
        uint32_t rev = 0;
        learning::Shot facts;
        learning::Taste taste = learning::Taste::GOOD;
        learning::Strength strength = learning::Strength::GOOD;
        uint32_t time = 0;
    };

    void begin(fs::FS *fileSystem, const String &directory);

    std::vector<Bean> list() const;
    bool find(const Selection &recipe, Bean &bean, BeanDrink &drink) const;
    Selection active() const;
    // What to go back to: the last recipe in use (empty when it is gone), and the last profile chosen without beans.
    Selection recent() const;
    String ownProfile() const;
    void rememberProfile(const String &id);
    Pending pending() const;
    bool asksReviews() const;
    learning::Grinder grinder() const;
    // Changes whenever anything here does, so a screen knows when to look again.
    uint32_t version() const { return changes; }

    // Adds or changes a bag. Returns an error text, or nullptr and the stored bag.
    const char *save(JsonObjectConst obj, Bean &stored);
    bool remove(const String &beanId);
    bool select(const Selection &recipe); // both empty = no beans in use
    bool setGrinder(const learning::Grinder &grinder);
    // The settings screen on the machine changed the recipe by hand.
    bool adjust(const Selection &recipe, float temperature, float dose, float yield, float time);

    // Turned off, a shot still waits for a review but nothing asks for it. Turned on again it asks from the next shot on.
    bool setAsksReviews(bool ask);
    void shotSaved(uint32_t shot, const Selection &recipe);
    void askedForReview();
    void forgetReview(uint32_t shot);
    Result review(const Review &review);
    // Takes the newest change (or the waiting grind advice) back. shot is the one whose review made it.
    bool undo(const Selection &recipe, uint32_t &shot);
    bool grindDone(const Selection &recipe);

  private:
    Bean *bean(const String &id);
    bool usable(const Selection &recipe) const; // not gone and not put away
    bool store(const Bean &changed);            // to disk first, then in memory
    bool storeState();
    static uint32_t nextRev(Bean &bean, BeanDrink &drink);
    static void setGrind(Bean &bean, BeanDrink &drink, float grind);
    static void setValue(Bean &bean, BeanDrink &drink, learning::Step step, const learning::Values &values);
    static void remember(BeanDrink &drink, const BeanChange &change);
    static void changedByHand(Bean &bean, BeanDrink &drink);

    mutable std::recursive_mutex mutex;
    fs::FS *fs = nullptr;
    String dir;
    std::vector<Bean> beans;
    Selection selected;
    Selection lastSelected;
    String lastProfile;
    Pending waiting;
    bool askReviews = true;
    learning::Grinder grinderSettings;
    std::atomic<uint32_t> changes{1};
};

#endif // BEANBOOK_H
