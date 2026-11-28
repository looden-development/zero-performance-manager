// Evaluate the actual rule with synthetic Polkit subjects. This never contacts polkitd.
const fs = require("node:fs");
const vm = require("node:vm");
const assert = require("node:assert/strict");
let decide;
vm.runInNewContext(fs.readFileSync(process.argv[2], "utf8"), {
    polkit: { Result: { YES: "yes", NO: "no" }, addRule(rule) { decide = rule; } }
});
const video = process.argv[3] === "videomem";
const dedicated = video ? "org.zero-performance.videomem" : "org.zero-performance.cpu-profile";
const generic = "org.freedesktop.policykit.exec";
const helper = "/usr/libexec/zero-performance/" + (video ? "zpm-videomem" : "zpm-cpu-profile");
for (const id of [dedicated, generic, "unrelated.action"])
    for (const program of [helper, "/usr/bin/true", undefined])
        for (const user of ["root", "other", undefined])
            for (const grant of [true, false])
                for (const active of [true, false]) {
                    const subject = { active, local: active, isInGroup: name => (video && name === "zpm-tuning") || (grant && name === (video ? "zpm-videomem" : "zpm-tuning")) };
                    const action = { id, lookup: key => {
                        assert.ok(key === "program" || key === "user");
                        return { program, user }[key];
                    }};
                    let expected;
                    if (id === dedicated)
                        expected = program === helper && user === "root" && grant ? "yes" : "no";
                    if (id === generic && program === helper) expected = "no";
                    assert.equal(decide(action, subject), expected);
                }
