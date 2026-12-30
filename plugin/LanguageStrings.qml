/* Upstream Omarchy translation helper (modified)
Copyright (c) David Heinemeier Hansson

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/
// Adapted from Omarchy Commons.Translations (MIT); en/fi catalog fallback.
import QtQuick
import qs.Commons
import qs.Commons as Commons

// Strings for a plugin that ships its own catalogs, following the language
// picked under Setup > Region > Language the same way the shell's I18n does. Point it
// at a directory of flat JSON catalogs, one per registry code (en.json,
// da.json, pt-BR.json, ...):
//
//   Commons.Translations { id: strings; directory: Qt.resolvedUrl("i18n") }
//   Text { text: strings.t("panel.title") }
//   Text { text: strings.tn("panel.items", count).arg(Commons.I18n.formatNumber(count)) }
//
// A catalog value is a string, or an object of plural forms keyed by CLDR
// category ({"one": "%1 item", "other": "%1 items"}) for strings that count.
//
// A string missing from the current language falls back to its base
// language (pt-BR to pt), then to en.json, then to the key itself, so a
// plugin can ship English alone and gain languages one file at a time.
// Switching language re-renders bindings that call t() without a restart.
QtObject {
  id: root

  // A filesystem path or file:// URL (Qt.resolvedUrl("i18n") from the plugin).
  property var directory: ""

  property string preference: "auto"
  readonly property string language: ["en","fi","de"].includes(preference) ? preference : (["fi","de"].includes(I18n.language) ? I18n.language : "en")
  readonly property string baseLanguage: language.split("-")[0]
  readonly property string directoryPath: String(directory).replace(/^file:\/\//, "").replace(/\/+$/, "")

  // Read synchronously on the first lookup and on every change (WatchedFile),
  // and keep the maps bound to the watched files.
  readonly property var englishStrings: parseCatalog(englishFile.text)
  readonly property var baseStrings: parseCatalog(baseFile.text)
  readonly property var languageStrings: parseCatalog(languageFile.text)
  readonly property var strings: {
    var merged = ({})
    var layers = [root.englishStrings, root.baseStrings, root.languageStrings]
    for (var i = 0; i < layers.length; i++)
      for (var key in layers[i])
        if (typeof layers[i][key] === "string" || (layers[i][key] && typeof layers[i][key] === "object")) merged[key] = layers[i][key]
    return merged
  }

  function t(key, fallback) {
    var value = root.strings[key]
    if (value && typeof value === "object") value = value.other
    if (typeof value === "string" && value.length > 0) return value
    return fallback !== undefined ? fallback : key
  }

  // The form of a plural entry for count, by the language's plural rules.
  // The layer that carries the entry decides which language's rules apply.
  function tn(key, count, fallback) {
    var layers = [[root.languageStrings, root.language], [root.baseStrings, root.baseLanguage], [root.englishStrings, "en"]]
    for (var i = 0; i < layers.length; i++) {
      var entry = layers[i][0][key]
      var value = typeof entry === "string" ? entry : (entry && (entry[count === 1 ? "one" : "other"] || entry.other))
      if (typeof value === "string" && value.length > 0) return value
    }
    return fallback !== undefined ? fallback : key
  }

  function parseCatalog(raw) {
    try {
      var parsed = JSON.parse(raw || "{}")
      return (parsed && typeof parsed === "object" && !Array.isArray(parsed)) ? parsed : ({})
    } catch (e) {
      return ({})
    }
  }

  function catalogPath(code) {
    return root.directoryPath !== "" ? root.directoryPath + "/" + code + ".json" : ""
  }

  property WatchedFile englishFile: WatchedFile {
    path: root.catalogPath("en")
  }

  // Only read for a regional code; for "da" the language file covers it.
  property WatchedFile baseFile: WatchedFile {
    path: root.baseLanguage !== root.language && root.baseLanguage !== "en" ? root.catalogPath(root.baseLanguage) : ""
  }

  property WatchedFile languageFile: WatchedFile {
    path: root.language !== "en" ? root.catalogPath(root.language) : ""
  }
}
