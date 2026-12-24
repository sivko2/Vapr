// Vapr fingerprint shield. Injected into every frame before any page script runs.
//
// Goal: every Vapr user looks the same (uniform profile) instead of random.
//  - navigator and screen report one common, generic Windows desktop,
//  - canvas, WebGL and audio readbacks get a subtle noise that is fixed for
//    the tab (seed) so pages keep working but cannot fingerprint the GPU,
//  - WebRTC, Battery, Bluetooth, USB, HID, Serial and device lists are gone.
(function ()
{
    "use strict";

    // Per-tab noise seed, filled in by Vapr
    const SEED = "__VAPR_SEED__";

    // Defines a read-only getter on an object (ignores objects that refuse it)
    function fix(target, name, value)
    {
        try
        {
            Object.defineProperty(target, name, { get: function () { return value; }, configurable: true });
        }
        catch (e)
        {
        }
    }

    // Removes a property from an object and its prototype chain
    function remove(target, name)
    {
        try
        {
            Object.defineProperty(target, name, { get: function () { return undefined; }, configurable: true });
            delete target[name];
        }
        catch (e)
        {
        }
    }

    // 32-bit hash of the seed, computed once
    let seedHash = 2166136261;

    for (let i = 0; i < SEED.length; i++)
    {
        seedHash = Math.imul(seedHash ^ SEED.charCodeAt(i), 16777619);
    }

    // 32-bit hash of the seed and a number (deterministic noise source)
    function hash(n)
    {
        let h = Math.imul(seedHash ^ n, 0x9e3779b1);
        h ^= h >>> 13;
        h = Math.imul(h, 0x5bd1e995);
        h ^= h >>> 15;

        return h >>> 0;
    }

    // --- Uniform navigator ------------------------------------------------------

    const nav = Navigator.prototype;
    fix(nav, "hardwareConcurrency", 4);
    fix(nav, "deviceMemory", 8);
    fix(nav, "platform", "Win32");
    fix(nav, "language", "en-US");
    fix(nav, "languages", Object.freeze(["en-US", "en"]));
    fix(nav, "maxTouchPoints", 0);
    fix(nav, "webdriver", false);
    fix(nav, "doNotTrack", null);
    remove(nav, "getBattery");
    remove(nav, "bluetooth");
    remove(nav, "usb");
    remove(nav, "hid");
    remove(nav, "serial");
    remove(nav, "xr");
    remove(nav, "connection");
    remove(nav, "keyboard");

    // Client hints: only the low-entropy values every Chrome on Windows sends
    try
    {
        if (navigator.userAgentData)
        {
            const uaData = navigator.userAgentData;
            const low = { brands: uaData.brands, mobile: false, platform: "Windows" };
            fix(Object.getPrototypeOf(uaData), "platform", "Windows");
            fix(Object.getPrototypeOf(uaData), "mobile", false);
            Object.getPrototypeOf(uaData).getHighEntropyValues = function ()
            {
                return Promise.resolve(Object.assign({}, low));
            };
        }
    }
    catch (e)
    {
    }

    // No device lists (cameras, microphones, speakers)
    try
    {
        if (navigator.mediaDevices)
        {
            navigator.mediaDevices.enumerateDevices = function () { return Promise.resolve([]); };
        }
    }
    catch (e)
    {
    }

    // --- Uniform screen ---------------------------------------------------------

    const scr = Screen.prototype;
    fix(scr, "width", 1920);
    fix(scr, "height", 1080);
    fix(scr, "availWidth", 1920);
    fix(scr, "availHeight", 1040);
    fix(scr, "availLeft", 0);
    fix(scr, "availTop", 0);
    fix(scr, "colorDepth", 24);
    fix(scr, "pixelDepth", 24);

    // The window reports its letterboxed content size only
    try
    {
        Object.defineProperty(window, "outerWidth", { get: function () { return window.innerWidth; }, configurable: true });
        Object.defineProperty(window, "outerHeight", { get: function () { return window.innerHeight; }, configurable: true });
        Object.defineProperty(window, "screenX", { get: function () { return 0; }, configurable: true });
        Object.defineProperty(window, "screenY", { get: function () { return 0; }, configurable: true });
        Object.defineProperty(window, "screenLeft", { get: function () { return 0; }, configurable: true });
        Object.defineProperty(window, "screenTop", { get: function () { return 0; }, configurable: true });
    }
    catch (e)
    {
    }

    // --- No WebRTC (no local IP leaks) ------------------------------------------

    remove(window, "RTCPeerConnection");
    remove(window, "webkitRTCPeerConnection");
    remove(window, "RTCDataChannel");
    remove(window, "RTCSessionDescription");
    remove(window, "RTCIceCandidate");

    // --- Canvas noise -----------------------------------------------------------

    // Changes the lowest bit of a few pixels, the same way for the whole tab
    function noisePixels(data)
    {
        for (let i = 0; i < data.length; i += 4)
        {
            const h = hash(i);

            if ((h & 0x3f) === 0)
            {
                data[i] ^= (h >>> 8) & 1;
                data[i + 1] ^= (h >>> 9) & 1;
                data[i + 2] ^= (h >>> 10) & 1;
            }
        }
    }

    try
    {
        const ctx2d = CanvasRenderingContext2D.prototype;
        const getImageData = ctx2d.getImageData;

        ctx2d.getImageData = function ()
        {
            const image = getImageData.apply(this, arguments);
            noisePixels(image.data);

            return image;
        };

        // Returns a noisy copy of a canvas (the page's canvas is left untouched)
        function noisyCopy(canvas)
        {
            if (!canvas.width || !canvas.height)
            {
                return canvas;
            }

            const copy = document.createElement("canvas");
            copy.width = canvas.width;
            copy.height = canvas.height;
            const ctx = copy.getContext("2d");
            ctx.drawImage(canvas, 0, 0);
            const image = getImageData.call(ctx, 0, 0, copy.width, copy.height);
            noisePixels(image.data);
            ctx.putImageData(image, 0, 0);

            return copy;
        }

        const canvasProto = HTMLCanvasElement.prototype;
        const toDataURL = canvasProto.toDataURL;
        const toBlob = canvasProto.toBlob;

        canvasProto.toDataURL = function ()
        {
            return toDataURL.apply(noisyCopy(this), arguments);
        };

        canvasProto.toBlob = function ()
        {
            return toBlob.apply(noisyCopy(this), arguments);
        };
    }
    catch (e)
    {
    }

    // --- WebGL: one generic GPU, noisy readback ---------------------------------

    // Unmasked vendor and renderer constants of WEBGL_debug_renderer_info
    const UNMASKED_VENDOR = 0x9245;
    const UNMASKED_RENDERER = 0x9246;

    function shieldWebGL(proto)
    {
        if (!proto)
        {
            return;
        }

        const getParameter = proto.getParameter;

        proto.getParameter = function (name)
        {
            if (name === UNMASKED_VENDOR)
            {
                return "Google Inc. (Intel)";
            }

            if (name === UNMASKED_RENDERER)
            {
                return "ANGLE (Intel, Intel(R) UHD Graphics Direct3D11 vs_5_0 ps_5_0, D3D11)";
            }

            return getParameter.apply(this, arguments);
        };

        const readPixels = proto.readPixels;

        proto.readPixels = function ()
        {
            readPixels.apply(this, arguments);
            const pixels = arguments[6];

            if (pixels && pixels.length)
            {
                noisePixels(pixels);
            }
        };
    }

    try
    {
        shieldWebGL(window.WebGLRenderingContext && WebGLRenderingContext.prototype);
        shieldWebGL(window.WebGL2RenderingContext && WebGL2RenderingContext.prototype);
    }
    catch (e)
    {
    }

    // --- Audio noise ------------------------------------------------------------

    try
    {
        const noisy = new WeakSet();
        const getChannelData = AudioBuffer.prototype.getChannelData;

        AudioBuffer.prototype.getChannelData = function ()
        {
            const data = getChannelData.apply(this, arguments);

            if (!noisy.has(data))
            {
                noisy.add(data);

                for (let i = 0; i < data.length; i += 97)
                {
                    data[i] += ((hash(i) & 0xff) - 128) * 1e-9;
                }
            }

            return data;
        };

        const getFloatFrequencyData = AnalyserNode.prototype.getFloatFrequencyData;

        AnalyserNode.prototype.getFloatFrequencyData = function (array)
        {
            getFloatFrequencyData.apply(this, arguments);

            for (let i = 0; i < array.length; i += 7)
            {
                array[i] += ((hash(i) & 0xff) - 128) * 1e-4;
            }
        };
    }
    catch (e)
    {
    }
})();
