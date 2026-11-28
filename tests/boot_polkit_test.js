const assert = require("node:assert/strict");
let rule;
require("node:vm").runInNewContext(require("node:fs").readFileSync(process.argv[2], "utf8"), {
    polkit: {Result: {YES:true, NO:false}, addRule: fn => rule=fn}
});
const config="/usr/libexec/zero-performance/zpm-boot-config";
const startup="/usr/libexec/zero-performance/zpm-boot-start";
for (const id of ["org.zero-performance.boot-profile","org.freedesktop.policykit.exec","unrelated"])
for (const program of [config,startup,"/usr/bin/true"])
for (const user of ["root","other"])
for (const runtime of [false,true])
for (const boot of [false,true]) {
    const action={id,lookup:key=>{ assert.ok(["program","user"].includes(key)); return {program,user}[key]; }};
    const subject={isInGroup:g=>({"zpm-tuning":runtime,"zpm-boot-tuning":boot})[g]};
    const expected=id==="org.zero-performance.boot-profile" ? program===config && user==="root" && runtime && boot :
        id==="org.freedesktop.policykit.exec" && [config,startup].includes(program) ? false : undefined;
    assert.equal(rule(action, subject),expected);
}
