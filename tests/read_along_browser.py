"""Exercise the generated offline player with a real Chromium media clock."""

import json
import sys
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def check_ranges(page):
    data = json.loads(page.locator("#data").text_content())
    for clip in data["clips"]:
        card = page.locator(f"#{clip['voice']}")
        audio = card.locator("audio")
        buttons = card.get_by_role("button")
        text = clip["text"].encode()
        assert card.locator(".text").text_content() == clip["text"]
        expect(buttons).to_have_count(len(clip["words"]))
        # Short words can pass between two rendered frames on a busy runner.
        # Seek while paused so we can check every range independently of frame rate.
        for index, word in enumerate(clip["words"]):
            begin, end = word["begin"], word["end"]
            middle = (word["start"] + word["stop"]) / (2 * data["rate"])
            audio.evaluate("(audio, time) => { audio.currentTime = time; }", middle)
            button = buttons.nth(index)
            expect(button).to_have_attribute("aria-current", "true")
            expect(card.locator("button[aria-current]")).to_have_count(1)
            expect(button).to_have_text(text[begin:end].decode())
            timing = card.locator("output")
            expect(timing).to_contain_text(f"Bytes [{begin}, {end})")
            expect(timing).to_contain_text(f"Chunk {word['chunk']} · {word['source']}")
        audio.evaluate("audio => { audio.currentTime = 0; }")
        current = card.locator("button[aria-current]")
        if clip["words"][0]["start"] == 0:
            expect(buttons.first).to_have_attribute("aria-current", "true")
            expect(current).to_have_count(1)
        else:
            expect(current).to_have_count(0)
        print(f"{clip['voice']}: checked {len(clip['words'])} highlights")


def check_playback(page):
    cafe = page.locator("#eleanor")
    harbor = page.locator("#iris")
    first = cafe.locator("audio")
    second = harbor.locator("audio")
    # Give the runner time to observe the targets of the interactive seeks.
    second.evaluate("audio => { audio.playbackRate = 0.5; }")
    cafe.get_by_role("button", name="Pay").focus()
    page.keyboard.press("Tab")
    expect(cafe.get_by_role("button", name="$12.50")).to_be_focused()
    page.keyboard.press("Enter")
    expect(first).to_have_js_property("paused", False)
    expect(cafe.locator("button[aria-current]")).to_have_text("$12.50")
    # Only the animation loop can advance the highlight without another seek.
    expect(cafe.locator("button[aria-current]")).to_have_text("3.5 kg")

    harbor.get_by_role("button", name="lighthouse").click()
    expect(second).to_have_js_property("paused", False)
    expect(harbor.locator("button[aria-current]")).to_have_text("lighthouse")
    expect(first).to_have_js_property("paused", True)
    expect(first).to_have_js_property("ended", False)
    for label, chunk in (("sunrise", 2), ("lighthouse", 1)):
        harbor.get_by_role("button", name=label).press("Space")
        expect(harbor.locator("button[aria-current]")).to_have_text(label)
        expect(harbor.locator("output")).to_contain_text(f"Chunk {chunk}")

    cafe.get_by_role("button", name="5:45 pm").click()
    expect(second).to_have_js_property("paused", True)
    expect(first).to_have_js_property("ended", True)
    expect(cafe.locator("button[aria-current]")).to_have_count(0)
    print(
        "Verified live highlighting, keyboard controls, cross-chunk seeks and exclusive playback"
    )


with sync_playwright() as playwright:
    channel = sys.argv[2] if len(sys.argv) > 2 else "chrome"
    with playwright.chromium.launch(channel=channel, chromium_sandbox=True) as browser:
        page = browser.new_page(offline=True)
        page.set_default_timeout(5000)
        errors = []
        page.on("pageerror", lambda error: errors.append(str(error)))
        page.goto(Path(sys.argv[1]).resolve(strict=True).as_uri())
        expect(page.locator("#examples section")).to_have_count(3)
        check_ranges(page)
        check_playback(page)
        assert not errors, errors
