# Beans: a recipe per bag that learns from your reviews

Status: direction chosen 2026-12-24, built autonomously on request. Pictures: [display](assets/beans-display.png),
[web](assets/beans-web.png).

## Why
Pick the bag on the display and get the right profile with the settings that worked last time. After the shot, two taps
say how it tasted, and the next shot with those beans is a bit better. Nothing to remember.

## Goals
- Everything works on the display without a phone, and everything also works on the web page.
- One small change at a time, always shown, always undoable. Original profiles never change.

Not in scope: controlling the grinder (the machine can only advise), scanning bags, changing pressure curves.
Never touched: src/controller, lib/GaggiMateController.

## Approaches
1. In the display firmware (picked): works at the machine, profiles stay clean. Most work.
2. In the web page, with a copy of the profile per bag and drink: quick, but no review on the display and a cluttered list.
3. On another computer: easy to experiment with, but depends on that computer.

## Behaviour
**Bag:** name, roast, grind, and a recipe per drink (Espresso and Cappuccino to start with; up to four, added on the web page).
**Recipe:** profile, temperature difference from that profile, dose, weight in the cup, optional own grind,
and extra seconds when the time was changed on the display's settings screen.
An empty bag is put away and keeps its settings.

**Using a recipe** changes only the copy of the profile in memory: all temperatures shift by the same amount and all
weight targets scale to the recipe's weight. Saving on the display's settings screen saves to the recipe. Selecting
another normal profile stops using the bag; cleaning profiles do not, but the display then shows the cleaning profile.

**Profile or beans** (added 2026-12-26): a switch on the Brew screen, and on the web page's dashboard, once there is a
bag. "Profile" works as if there were no beans: the last profile chosen without them, as it is, and no questions.
"Beans" goes back to the last bag and drink, or asks which one. The left icon opens the profiles or the bags.

**Review:** Sour / Good / Bitter and Weak / Good / Strong. It appears after the shot. "Later" asks once more after the next
wake-up; after that it can still be done from the list of bags ("Review shot") or the web page. An unreviewed shot
changes nothing.

**Good is good** (added 2026-12-26): after Good and Good it stops asking for that drink. It asks again once the recipe or
the bag's grind changes, or after a review done on request that was not good. All questions can also be turned off on the
Beans web page; reviewing on request still works then.

**Learning** (first possible step wins; a step at its limit or one that made it worse before is skipped):

| Review | Fast shot | Normal | Slow shot |
|---|---|---|---|
| Sour | finer, warmer | warmer, finer | warmer, more |
| Bitter | cooler, less | cooler, coarser | coarser, cooler |
| Weak | less, finer | less, finer | less, finer |
| Strong | more, coarser | more, coarser | more, coarser |
| Sour and weak | finer, warmer | same | same |
| Bitter and strong | coarser, cooler | same | same |
| Sour and strong | more, warmer | same | same |
| Bitter and weak | no change, check the puck | same | same |

- Steps: 1 °C, 2 to 3 g, one grinder step. A step straight back on the same setting is half as big.
- Limits: 3 °C from where you started, 1.5 to 2.5 times the dose.
- Worse than before the last change: that change is taken back, unless another shot already showed that it was not worse.
- A grind step is advice, shown right after the review, and only counts after "Done". "Later" keeps it waiting.
- A shot counts once (a review that changed nothing may be redone), and only if the recipe is still the one it was made with.
- A shot does not count when it was more than 2 °C too cold on average or was stopped too early.

## Builder's calls
- Fast is under 22 s and slow over 45 s. When the shot ended by time, the weight tells instead: 20% over or under target.
- Stopping by hand without a scale is normal use, so only shots under 15 s are "too early" there.
- The second tap saves the review, so there is no Save button on the display. "Undo" takes a change back.
- At most 20 bags. The display shows accented letters without their accent, because its font has none.

## Parts
| Part | Job |
|---|---|
| `models/bean.h` | The data and its JSON |
| `core/BeanLearning.h` | The rules above, no other dependencies |
| `core/BeanBook` | Bags on disk (`/b`), selection, waiting review, applying a review, undo |
| `plugins/BeansPlugin` | Links the book to profiles, shots and the web page (`req:beans:*`) |
| `ui/default/BeanScreens` | The display screens, drawn over the Brew screen |
| `web/src/pages/Beans` | The web pages |

A shot's notes get `strength` and a machine-owned `bean` object (bag, drink, recipe revision, seconds, temperature error).

## Testing
Unit tests for the rules and the book, simulator tests for the full loop, web tests, a device build. Installing is a separate decision.
