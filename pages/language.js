const languageSwitch = document.querySelector("#site-language");
const languageButtons = languageSwitch.querySelectorAll("[data-language]");
const preferenceKey = "valet-site-language";
const url = new URL(location.href);
const listeners = new Set();
const translations = [...document.querySelectorAll("[data-en]")].map((element) => ({
  zh: element.textContent,
  en: element.dataset.en,
  apply: (value) => { element.textContent = value; },
}));
for (const attribute of ["aria-label", "content"]) {
  for (const element of document.querySelectorAll(`[data-en-${attribute}]`)) {
    translations.push({
      zh: element.getAttribute(attribute),
      en: element.getAttribute(`data-en-${attribute}`),
      apply: (value) => element.setAttribute(attribute, value),
    });
  }
}

let savedLanguage;
try { savedLanguage = localStorage.getItem(preferenceKey); } catch {}
const browserLanguage = navigator.language.toLowerCase().startsWith("zh") ? "zh" : "en";
let language = [url.searchParams.get("lang"), savedLanguage, browserLanguage]
  .find((value) => value === "zh" || value === "en");

export function translate(zh, en) {
  return language === "en" ? en : zh;
}

export function onLanguageChange(listener) {
  listeners.add(listener);
  listener(language);
}

function applyLanguage() {
  document.documentElement.lang = translate("zh-CN", "en");
  for (const translation of translations) translation.apply(translation[language]);
  for (const button of languageButtons) {
    button.setAttribute("aria-pressed", String(button.dataset.language === language));
  }
  for (const listener of listeners) listener(language);
}

for (const button of languageButtons) {
  button.addEventListener("click", () => {
    const selectedLanguage = button.dataset.language;
    if (selectedLanguage === language) return;
    language = selectedLanguage;
    try { localStorage.setItem(preferenceKey, language); } catch {}
    // Use the current URL so switching languages preserves the active section anchor.
    const current = new URL(location.href);
    current.searchParams.set("lang", language);
    history.replaceState(history.state, "", current);
    applyLanguage();
  });
}

applyLanguage();
languageSwitch.hidden = false;
