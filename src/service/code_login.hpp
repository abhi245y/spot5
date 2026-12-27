// spot5 - Sign in with a code: the person approves this console on Spotify's
// own page, on any phone or computer, so we never see a password.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// OAuth 2.0 device authorization grant (RFC 8628), as librespot documents it
// (docs/device-authorization.md): ask for a code, show it, poll until Spotify
// hands out an access token. That runs on a thread of its own; view() and
// take_token() never wait for the network. An expired code is renewed, and a
// failed request is tried again. Destroying it cancels.
//
// The device code and the tokens are never logged; the refresh token is not
// even kept.

#pragma once

#include <chrono>
#include <memory>
#include <string>

namespace service
{

class CodeLogin
{
  public:
    struct View
    {
        std::string code;  // to type at `page`; empty while there is none
        std::string page;  // the page's address, without "https://"
        std::string link;  // for the QR code: the page with the code filled in
        std::string error; // why there is no code, one sentence for the screen
    };

    // Starts asking `base` (https://accounts.spotify.com; a test gives its own).
    // `second` is how long the protocol's seconds last; a test shortens it.
    static std::unique_ptr<CodeLogin> start(const std::string &client_id, const std::string &base,
                                            std::chrono::milliseconds second = std::chrono::seconds(1));

    // Does not wait for a request under way: the thread ends on its own.
    ~CodeLogin();
    CodeLogin(const CodeLogin &) = delete;
    CodeLogin &operator=(const CodeLogin &) = delete;

    View view() const;
    // The access token, once, after the person approved; empty otherwise.
    std::string take_token();

  private:
    struct Shared;
    CodeLogin() = default;
    static void *entry(void *shared);

    std::shared_ptr<Shared> shared_;
};

} // namespace service
