// spot5 - Host check for screens/notice: a hold stays explained whatever else is said meanwhile.
// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include <cassert>
#include <cstdio>

#include "screens/notice.hpp"
#include "service/failure.hpp"

using Reason = cspot::TrackFailure::Reason;

// What the core keeps of a failure (service/failure.hpp), for the app and for the card.
void failures()
{
    const cspot::TrackFailure memory{Reason::NO_MEMORY, "", false}, last{Reason::DOWNLOAD, "Gunjo", false},
        third{Reason::DOWNLOAD, "Gunjo", true}, login{Reason::LOGIN_REFUSED, "Gunjo", false};
    // The app's message stays for as long as playback is stopped by it.
    assert(service::stays(memory) && service::stays(third) && service::stays(login) && !service::stays(last));

    for (const auto &failure : {memory, last, third, login})
    {
        // Playback stopped while the app is closed: the card says it, and the app when it is back.
        service::FailureNews news;
        news.update(failure, true, false);
        for (int i = 0; i < 3; ++i)
            news.update(std::nullopt, true, false);
        assert(news.card() == service::failure_text(failure));
        const auto told = news.take();
        assert(told && told->reason == failure.reason && told->name == failure.name);
        // Told once. The card goes on saying it until the music does.
        news.update(std::nullopt, true, true);
        assert(!news.take() && !news.card().empty());
        news.update(std::nullopt, false, true);
        assert(news.card().empty());

        // Play was pressed on the card: an app that opens later hears nothing.
        news.update(failure, true, false);
        news.update(std::nullopt, false, false);
        assert(news.card().empty() && !news.take());
    }

    // The queue went on with the next song: only for an app that is there.
    service::FailureNews news;
    news.update(last, false, false);
    assert(news.card().empty() && !news.take());
    news.update(last, false, true);
    assert(news.card().empty() && news.take());
}

int main()
{
    failures();

    screens::Notice notice;
    const std::string held = screens::Notice::kHeldText, added = "Added to Liked Songs";

    // A message of its own goes after a few seconds.
    assert(!notice.update(0, "", false, false, 0.1f) && !notice.up());
    assert(notice.update(1, added, false, false, 0.1f) && notice.up());
    assert(!notice.update(1, added, false, false, 4.0f) && !notice.up());

    // A hold is explained at once, for as long as it lasts.
    assert(notice.update(1, added, false, true, 0.1f) && notice.text == held);
    assert(!notice.update(1, added, false, true, 600.0f) && notice.up());

    // Another message takes its place, and gives it back without a sound.
    assert(notice.update(2, added, false, true, 0.1f) && notice.text == added);
    assert(!notice.update(2, added, false, true, 1.0f) && notice.text == added);
    assert(!notice.update(2, added, false, true, 4.0f) && notice.text == held && notice.up());

    // Over: it goes at once.
    assert(!notice.update(2, added, false, false, 0.1f) && !notice.up());

    // The hold begins while another message is up: that one is read first.
    assert(notice.update(3, added, false, false, 0.1f));
    assert(!notice.update(3, added, false, true, 0.1f) && notice.text == added);
    assert(notice.update(3, added, false, true, 4.0f) && notice.text == held);

    // The limit was reached. That message stays, and is not taken for the other.
    const std::string paused = "Paused";
    assert(notice.update(4, paused, true, true, 0.1f) && notice.text == paused);
    assert(!notice.update(4, paused, true, false, 60.0f) && notice.text == paused && notice.up());
    // Taken back by the controller, while the next hold has begun.
    assert(notice.update(5, "", false, true, 0.1f) && notice.text == held);
    // Ending the hold while another message is up leaves that alone.
    assert(notice.update(6, added, false, true, 0.1f));
    assert(!notice.update(6, added, false, false, 0.1f) && notice.text == added && notice.up());

    std::puts("notice: ok");
}
