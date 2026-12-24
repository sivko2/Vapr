// Vapr consent helper. Runs in an isolated world of every frame (pages cannot
// see it) and answers cookie banners with the least consent: it clicks
// "Reject all" / "Only necessary". Vapr keeps the answer (a cookie) for the
// lifetime of the browser window only, so a site asks once per window.
(function ()
{
    "use strict";

    // How long a frame is watched for a banner that appears late, in milliseconds
    const WATCH_MS = 20000;

    // Pause between two searches while the page keeps changing, in milliseconds
    const THROTTLE_MS = 300;

    // "Reject" buttons of common consent managers
    const SELECTORS =
    [
        "#onetrust-reject-all-handler",
        ".ot-pc-refuse-all-handler",
        "#CybotCookiebotDialogBodyButtonDecline",
        "#CybotCookiebotDialogBodyLevelButtonLevelOptinDeclineAll",
        "#didomi-notice-disagree-button",
        ".didomi-continue-without-agreeing",
        "button[data-testid='uc-deny-all-button']",
        ".qc-cmp2-summary-buttons button[mode='secondary']",
        "#truste-consent-required",
        ".cmplz-btn.cmplz-deny",
        ".cky-btn-reject",
        "#cookie_action_close_header_reject",
        ".iubenda-cs-reject-btn",
        "[data-cookiefirst-action='reject']",
        "a._brlbs-refuse-btn",
        ".cc-deny",
        ".cm__btn[data-role='necessary']",
        "#axeptio_btn_dismiss",
        "#tarteaucitronAllDenied2",
        ".klaro .cm-btn-decline",
        "button.sp_choice_type_REJECT_ALL",
        "#W0wltc"
    ];

    // Button texts that give the least consent (English, Slovenian, German, French, Italian, Spanish, Croatian)
    const WORDS = new Set(
    [
        "reject", "reject all", "reject all cookies", "decline", "decline all", "deny", "deny all",
        "refuse", "refuse all", "only necessary", "necessary only", "only essential", "essential only",
        "only necessary cookies", "use necessary cookies only", "allow necessary only", "allow essential only",
        "continue without accepting", "disagree",
        "zavrni", "zavrni vse", "zavrnem", "zavrni piškotke", "samo nujni", "samo nujne", "samo nujni piškotki",
        "dovoli samo nujne", "sprejmi samo nujne", "nadaljuj brez sprejetja",
        "ablehnen", "alle ablehnen", "nur notwendige", "nur notwendige cookies", "nur essenzielle", "nur essenzielle cookies",
        "tout refuser", "refuser", "continuer sans accepter",
        "rifiuta", "rifiuta tutto", "rechazar", "rechazar todo",
        "odbij", "odbij sve", "samo nužni"
    ]);

    // Ids and classes of elements that hold a cookie banner
    const BANNER = /cookie|consent|gdpr|cmp|privacy|piškot|piskot|didomi|onetrust|cybot|usercentrics|truste|sp_message|banner/i;

    // Clickable elements
    const CLICKABLE = "button, a, [role='button'], input[type='button'], input[type='submit']";

    let done = false;
    let timer = 0;

    // True when the element is shown
    function visible(element)
    {
        return element.getClientRects().length > 0 && getComputedStyle(element).visibility !== "hidden";
    }

    // Normalized text of a button
    function label(element)
    {
        const text = element.tagName === "INPUT" ? element.value : (element.innerText || element.textContent || "");

        return text.replace(/\s+/g, " ").replace(/[.!:]+$/, "").trim().toLowerCase();
    }

    // True when one of the element's ancestors (up to 10 levels) looks like a cookie banner
    function inBanner(element)
    {
        let node = element;

        for (let level = 0; node && level < 10; ++level)
        {
            const name = (node.id || "") + " " + (typeof node.className === "string" ? node.className : "");

            if (BANNER.test(name) || (node.getAttribute && BANNER.test(node.getAttribute("aria-label") || "")))
            {
                return true;
            }

            node = node.parentElement || (node.getRootNode && node.getRootNode().host) || null;
        }

        return false;
    }

    // Document and the open shadow roots of its top-level elements (some banners live there)
    function roots()
    {
        const list = [document];

        if (document.body)
        {
            for (const child of document.body.children)
            {
                if (child.shadowRoot)
                {
                    list.push(child.shadowRoot);
                }
            }
        }

        return list;
    }

    // Finds and clicks a "reject" button; true when one was clicked
    function answer()
    {
        for (const root of roots())
        {
            for (const selector of SELECTORS)
            {
                const button = root.querySelector(selector);

                if (button && visible(button))
                {
                    button.click();

                    return true;
                }
            }

            for (const button of root.querySelectorAll(CLICKABLE))
            {
                if (WORDS.has(label(button)) && visible(button) && inBanner(button))
                {
                    button.click();

                    return true;
                }
            }
        }

        return false;
    }

    // Searches once, unless a search is already planned
    function schedule()
    {
        if (done || timer)
        {
            return;
        }

        timer = setTimeout(function ()
        {
            timer = 0;

            if (!done && answer())
            {
                done = true;
                observer.disconnect();
            }
        }, THROTTLE_MS);
    }

    const observer = new MutationObserver(schedule);

    if (answer())
    {
        return;
    }

    observer.observe(document.documentElement, { childList: true, subtree: true, attributes: true, attributeFilter: ["class", "style"] });
    setTimeout(function ()
    {
        done = true;
        observer.disconnect();
    }, WATCH_MS);
})();
