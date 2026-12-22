function cleanInfo(info) {
  var ret = {};
  for (var x in info) {
    if (x !== 'name' && x !== 'body' && x !== 'type' && x !== 'init') {
      ret[x] = info[x];
    }
  }
  return ret;
}

var module = new binaryen.Module();
module.setFeatures(binaryen.Features.MVP | binaryen.Features.MutableGlobals);

var initExpr = module.i32.const(1);
var global = module.addGlobal("a-global", binaryen.Type.i32, false, initExpr);

console.log("GetGlobal is equal: " + (global === module.getGlobal("a-global")));

var globalInfo = binaryen.getGlobalInfo(global);
console.log("getGlobalInfo=" + JSON.stringify(cleanInfo(globalInfo)));

const globalRef = binaryen.Global(global);
assert(globalRef.name === "a-global" && globalRef.type === binaryen.Type.i32);
assert(!globalRef.mutable && globalRef.init === initExpr);

var initExpInfo = binaryen.getExpressionInfo(globalInfo.init);
console.log("getExpressionInfo(init)=" + JSON.stringify(cleanInfo(initExpInfo)));
console.log(binaryen.emitText(globalInfo.init));

module.addGlobalExport("a-global", "a-global-exp");
module.addGlobalImport("a-global-imp", "module", "base", binaryen.Type.i32, false);
module.addGlobalImport("a-mut-global-imp", "module", "base", binaryen.Type.i32, true);
const imported = binaryen.Global(module.getGlobal("a-mut-global-imp"));
assert(imported.module === "module" && imported.base === "base");
assert(imported.mutable && imported.init === 0);

assert(module.validate());
console.log(module.emitText());

module.removeGlobal("a-global");
module.removeExport("a-global-exp");

assert(module.validate());
console.log(module.emitText());
