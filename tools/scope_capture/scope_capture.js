// WaveForms Script: save every Scope1 capture, unattended.
//
// Uses whatever Scope1 is set to -- it changes no setting, so set up the
// trigger, time base and channels in the Scope window first. Writes that
// setup to captures.log, then loops: arm Single, wait for the trigger, save
// the capture as CSV (data) and PNG (screenshot), note it in the log, re-arm.
// Re-arming straight away also catches events that come back later, such as
// a retry some minutes after a failed attempt, with nobody watching.
//
// Set `dir` (and `label`, if wanted) below, then run it from WaveForms'
// Script tool. Press Stop there to end it. Each capture is saved as
// [label_]YYYY-MM-DD_HH-MM-SS.csv and .png.

// --- Settings ---------------------------------------------------------------
// Folder for the captures and captures.log. It must already exist.
var dir = "C:/ws/home/temp_sensor/notes/scope/";
// Prefix for the file names, e.g. "kitchen", to tell boards apart when
// several share the folder. Leave "" for none.
var label = "";
// -----------------------------------------------------------------------------

dir = dir.replace(/\\/g, "/");
if (dir.charAt(dir.length - 1) != "/") {
    dir += "/";
}
var log = dir + "captures.log";

function pad(n) { return (n < 10 ? "0" : "") + n; }

function stamp() {
    var d = new Date();
    return d.getFullYear() + "-" + pad(d.getMonth() + 1) + "-" + pad(d.getDate()) + "_" +
           pad(d.getHours()) + "-" + pad(d.getMinutes()) + "-" + pad(d.getSeconds());
}

function note(text) {
    FileAppendLine(log, stamp() + " " + text);
    print(text);
}

// Each setting on its own, so one property this WaveForms version names
// differently cannot stop the rest.
function setting(name, read) {
    try { return name + "=" + read(); } catch (e) { return name + "=?"; }
}

note("setup: " + (label ? "label=" + label + " " : "") + [
    setting("mode",      function () { return Scope1.Trigger.Trigger.text; }),
    setting("source",    function () { return Scope1.Trigger.Source.text; }),
    setting("type",      function () { return Scope1.Trigger.Type.text; }),
    setting("condition", function () { return Scope1.Trigger.Condition.text; }),
    setting("level",     function () { return Scope1.Trigger.Level.value; }),
    setting("time_mode", function () { return Scope1.Time.Mode.text; }),
    setting("base",      function () { return Scope1.Time.Base.value; }),
    setting("position",  function () { return Scope1.Time.Position.value; }),
    setting("rate",      function () { return Scope1.Time.Rate.value; }),
    setting("samples",   function () { return Scope1.Time.Samples.value; }),
    setting("ch1_on",    function () { return Scope1.Channel1.checked; }),
    setting("ch1_range", function () { return Scope1.Channel1.Range.value; }),
    setting("ch1_offset",function () { return Scope1.Channel1.Offset.value; }),
    setting("ch1_mode",  function () { return Scope1.Channel1.SampleMode.text; }),
    setting("ch2_on",    function () { return Scope1.Channel2.checked; }),
    setting("ch2_range", function () { return Scope1.Channel2.Range.value; }),
    setting("ch2_offset",function () { return Scope1.Channel2.Offset.value; }),
    setting("ch2_mode",  function () { return Scope1.Channel2.SampleMode.text; }),
    setting("digital",   function () { return Scope1.Digital.checked; })
].join(" "));

var count = 0;

while (true) {
    Scope1.single();
    note("armed");

    if (!Scope1.wait()) {
        break;
    }

    var name = (label ? label + "_" : "") + stamp();
    Scope1.Export(dir + name + ".csv");
    Scope1.Export(dir + name + ".png");
    count++;
    note("capture " + count + " " + name);
}

note("stopped after " + count + " capture(s)");
