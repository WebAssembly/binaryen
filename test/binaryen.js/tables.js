const module = new binaryen.Module();

// Test table
const tableName = "a-table";
const tableMin = 5;
const tableMax = 15;
const tablePtr = module.addTable(tableName, tableMin, tableMax);

console.log("GetTable is equal: " + (tablePtr === module.getTable(tableName)));

const tableInfo = binaryen.getTableInfo(tablePtr);
console.log("getTableInfo=" + JSON.stringify(tableInfo));

// Test Wrapper
// get/set name
assert(binaryen.Table.getName(tablePtr) === tableName);
binaryen.Table.setName(tablePtr, "new-table-name");
assert(binaryen.Table.getName(tablePtr) === "new-table-name");
binaryen.Table.setName(tablePtr, tableName);

// get/set initial
assert(binaryen.Table.getInitial(tablePtr) === tableMin);
binaryen.Table.setInitial(tablePtr, 10);
assert(binaryen.Table.getInitial(tablePtr) === 10);
binaryen.Table.setInitial(tablePtr, tableMin);

// hasMax
assert(binaryen.Table.hasMax(tablePtr) === true);

// get/set max
assert(binaryen.Table.getMax(tablePtr) === tableMax);
binaryen.Table.setMax(tablePtr, 20);
assert(binaryen.Table.getMax(tablePtr) === 20);
binaryen.Table.setMax(tablePtr, tableMax);

// get/set type
assert(binaryen.Table.getType(tablePtr) === binaryen.Type.funcref);
binaryen.Table.setType(tablePtr, binaryen.Type.anyref);
assert(binaryen.Table.getType(tablePtr) === binaryen.Type.anyref);
binaryen.Table.setType(tablePtr, binaryen.Type.funcref);

// get/set init
const init = module.ref.null(binaryen.HeapType.func);
binaryen.Table.setInit(tablePtr, init);
assert(binaryen.Table.getInit(tablePtr) === init);
binaryen.Table.setInit(tablePtr, 0);

// is/set 64
binaryen.Table.set64(tablePtr, true);
assert(binaryen.Table.is64(tablePtr));
assert(binaryen.getTableInfo(tablePtr).is64);
binaryen.Table.set64(tablePtr, false);

const tableRef = binaryen.Table(tablePtr);
assert(tableRef.name === tableName);
assert(tableRef.initial === tableMin);
assert(tableRef.max === tableMax);
assert(tableRef.type === binaryen.Type.funcref);
assert(!tableRef.is64());
assert(!("64" in tableRef));

module.addTableImport("imported", "env", "table");
const imported = binaryen.Table(module.getTable("imported"));
assert(imported.module === "env" && imported.base === "table");
assert(!("max" in binaryen.getTableInfo(imported)));
module.removeTable("imported");

// ElementSegment wrapper
module.setFeatures(binaryen.Features.ReferenceTypes | binaryen.Features.BulkMemory);
module.addFunction("f", binaryen.Type.none, binaryen.Type.none, [], module.nop());
module.addTable("other", 1, 1);
const offset = module.i32.const(0);
const segmentPtr = module.addActiveElementSegment(tableName, "active", ["f"], offset);
const segment = binaryen.ElementSegment(segmentPtr);
assert(segment instanceof binaryen.ElementSegment);
assert((segment | 0) === segmentPtr);
assert(segment.name === "active" && !segment.passive);
assert(segment.table === tableName && segment.offset === offset);
assert(segment.type === binaryen.Type.funcref && segment.length === 1);
assert(segment.getData(0) === "f");
assert(binaryen.RefFunc.getFunc(segment.getExpressionAt(0)) === "f");

segment.name = "renamed";
module.updateMaps();
assert(module.getElementSegment("renamed") === segmentPtr);
assert(binaryen.ElementSegment(module.getElementSegment("active")) === null);
binaryen.ElementSegment.setTable(segmentPtr, "other");
assert(segment.table === "other");

const passivePtr = module.addElementSegment(null, "passive", binaryen.Type.funcref, [init], null);
const passive = binaryen.ElementSegment(passivePtr);
assert(passive.passive && passive.table === null && passive.offset === null);
assert(passive.getExpressionAt(0) === init && passive.getData(0) === "");

// Cleanup
assert(module.validate());
console.log(module.emitText());

module.dispose();
