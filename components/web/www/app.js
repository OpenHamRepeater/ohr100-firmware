"use strict";

const byId = (id) => document.getElementById(id);
const say = (text) => { byId("message").textContent = text; };

/* The Authorization header, kept until the tab closes. */
const AUTH_KEY = "authorization";

/* Pages to return to after logging in. Nothing else, so a link cannot use the
 * login page to send someone to another site. */
const PRIVATE_PATHS = ["/", "/wifi", "/settings"];

function toLogin() {
  location.replace("/login?next=" + encodeURIComponent(location.pathname));
}

/* Call the REST API. Resolves to the reply, or throws with a readable message. */
async function api(path, options = {}) {
  const response = await fetch("/api/v1" + path, {
    ...options,
    /* Stops the browser showing its own password box. */
    credentials: "omit",
    headers: { ...options.headers, Authorization: sessionStorage.getItem(AUTH_KEY) ?? "" },
  });
  const reply = response.status === 204 ? null : await response.json().catch(() => null);
  if (!response.ok) {
    if (response.status === 401 && document.body.dataset.page !== "login") {
      sessionStorage.removeItem(AUTH_KEY);
      toLogin();
    }
    throw new Error(reply?.error ?? "Request failed (" + response.status + ")");
  }
  return reply;
}

/* Change some settings, e.g. saveConfig({ wifi: { ap_mode: 2 } }). */
const saveConfig = (modules) => api("/config", {
  method: "PATCH",
  headers: { "Content-Type": "application/json" },
  body: JSON.stringify({ format: 1, ...modules }),
});

const wifiConfig = async () => (await api("/config/wifi")).wifi;

function onSubmit(form, action) {
  form.addEventListener("submit", (event) => {
    event.preventDefault();
    say("Saving...");
    action().catch((error) => say(error.message));
  });
}

const pages = {
  async login() {
    const form = byId("login");
    form.addEventListener("submit", (event) => {
      event.preventDefault();
      say("Logging in...");
      const { username, password } = form.elements;
      /* Both are plain ASCII if they can be right at all. */
      const text = username.value.trim().toUpperCase() + ":" + password.value;
      const bytes = String.fromCharCode(...new TextEncoder().encode(text));
      sessionStorage.setItem(AUTH_KEY, "Basic " + btoa(bytes));
      api("/status")
        .then(() => {
          const next = new URLSearchParams(location.search).get("next");
          location.replace(PRIVATE_PATHS.includes(next) ? next : "/");
        })
        .catch((error) => {
          sessionStorage.removeItem(AUTH_KEY);
          say(error.message);
        });
    });
  },

  async home() {
    const status = await api("/status");
    byId("name").textContent = status.ap.ssid;
    byId("network").textContent = status.network.connected
      ? "Network address: " + status.network.ip
      : "Not connected to a network.";
  },

  async portal() {},

  async wifi() {
    const form = byId("join");
    const forget = byId("forget");
    const networks = byId("networks");
    const rescan = byId("rescan");

    const scan = async () => {
      rescan.disabled = true;
      say("Scanning for Wi-Fi networks...");
      try {
        const result = await api("/wifi/scan");
        networks.replaceChildren(new Option("Select a discovered network...", ""));
        for (const ssid of result.networks) {
          networks.add(new Option(ssid, ssid));
        }
        say(result.networks.length
          ? "Found " + result.networks.length + " network(s)."
          : "No networks found. You can enter an SSID manually.");
      } finally {
        rescan.disabled = false;
      }
    };

    networks.addEventListener("change", () => {
      if (networks.value) {
        form.elements.ssid.value = networks.value;
      }
    });
    rescan.addEventListener("click", () => scan().catch((error) => say(error.message)));

    onSubmit(form, async () => {
      const ssid = form.elements.ssid.value;
      /* Read these first: the access point drops shortly after saving. */
      const { ap } = await api("/status");
      const { ap_mode: mode } = await wifiConfig();
      await saveConfig({ wifi: { ssid, password: form.elements.password.value } });
      forget.hidden = false;
      if (mode === 1) {
        say("Saved, but the access point is set to always on, so the network will " +
            "not be joined. Change that under Settings.");
      } else {
        say("Joining " + ssid + ". The access point will turn off. Look for " +
            ap.ssid + " in your router's device list to find the address." +
            (mode === 0 ? "" : " If it cannot connect, the access point returns in " +
                               "about 30 seconds."));
      }
    });

    forget.addEventListener("click", () => {
      saveConfig({ wifi: { ssid: null, password: null } })
        .then(() => {
          form.reset();
          form.elements.ssid.value = "";
          networks.value = "";
          forget.hidden = true;
          say("Network forgotten.");
        })
        .catch((error) => say(error.message));
    });

    const { ssid } = await wifiConfig();
    form.elements.ssid.value = ssid;
    forget.hidden = ssid === "";
    await scan().catch((error) => say(error.message));
  },

  async settings() {
    const form = byId("settings");
    onSubmit(form, async () => {
      const wifi = { ap_mode: Number(form.elements.ap_mode.value) };
      const password = form.elements.ap_password.value;
      if (password) {
        wifi.ap_password = password;    /* blank leaves it unchanged */
      }
      await saveConfig({ wifi });
      form.elements.ap_password.value = "";
      say("Saved. You may need to reconnect.");
    });

    form.elements.ap_mode.value = (await wifiConfig()).ap_mode;
    /* Not before, or an unloaded form could overwrite the saved mode. */
    form.querySelector("button").disabled = false;
  },
};

const page = document.body.dataset.page;
if (page !== "login" && page !== "portal" && !sessionStorage.getItem(AUTH_KEY)) {
  toLogin();
} else {
  byId("logout")?.addEventListener("click", () => {
    sessionStorage.removeItem(AUTH_KEY);
    location.replace("/login");
  });
  pages[page]().catch((error) => say(error.message));
}
