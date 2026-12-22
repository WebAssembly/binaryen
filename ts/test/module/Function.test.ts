import * as assert from "node:assert";
import {
	beforeEach,
	suite,
	test,
} from "node:test";
import * as binaryen from "../../src/binaryen.ts";



suite("Function", () => {
	let mod: binaryen.Module;
	let funcRef: binaryen.FunctionRef;
	let funcInfo: binaryen.Module.Function;

	beforeEach(() => {
		mod = new binaryen.Module();
		funcRef = mod.functions.add(
			"a-function",
			binaryen.createType([binaryen.Type.i32, binaryen.Type.i32]),
			binaryen.Type.i32,
			[binaryen.Type.i32, binaryen.Type.f64],
			mod.wasm.local.tee(2, mod.wasm.i32.add(
				mod.wasm.local.get(0, binaryen.Type.i32),
				mod.wasm.local.get(1, binaryen.Type.i32),
			), binaryen.Type.i32),
		);
		assert.strictEqual(mod.functions.count(), 1);
		funcInfo = new binaryen.Module.Function(funcRef);
	});

	test(".constructor", () => {
		assert.partialDeepStrictEqual(funcInfo, {
			module: "",
			base: "",
			name: "a-function",
			params: binaryen.createType([binaryen.Type.i32, binaryen.Type.i32]),
			results: binaryen.Type.i32,
			numVars: 2,
			numLocals: 4,
		});
		assert.deepStrictEqual(funcInfo.vars, [binaryen.Type.i32, binaryen.Type.f64]);
	});

	test("`Module#functions.get` returns the ref returned by `Module#functions.add`.", () => {
		assert.strictEqual(funcRef, mod.functions.get("a-function"));
	});

	test("module is valid.", () => {
		assert.ok(mod.validate());
		assert.strictEqual(mod.emitText(), `(module
 (type $0 (func (param i32 i32) (result i32)))
 (func $a-function (param $0 i32) (param $1 i32) (result i32)
  (local $2 i32)
  (local $3 f64)
  (local.tee $2
   (i32.add
    (local.get $0)
    (local.get $1)
   )
  )
 )
)
`);
	});

	test("#getVar", () => {
		assert.strictEqual(funcInfo.getVar(0), binaryen.Type.i32);
		assert.strictEqual(funcInfo.getVar(1), binaryen.Type.f64);
	});

	test("has/get/set local names.", () => {
		assert.ok(!funcInfo.hasLocalName(0));
		assert.ok(!funcInfo.hasLocalName(1));
		assert.ok(!funcInfo.hasLocalName(2));
		assert.ok(!funcInfo.hasLocalName(3));

		assert.throws(() => funcInfo.getLocalName(0));
		assert.throws(() => funcInfo.getLocalName(1));
		assert.throws(() => funcInfo.getLocalName(2));
		assert.throws(() => funcInfo.getLocalName(3));

		funcInfo.setLocalName(0, "a");
		funcInfo.setLocalName(1, "b");
		funcInfo.setLocalName(2, "ret");
		assert.strictEqual(funcInfo.getLocalName(0), "a");
		assert.strictEqual(funcInfo.getLocalName(1), "b");
		assert.strictEqual(funcInfo.getLocalName(2), "ret");

		// `new Function().setLocalName()` has the same side-effect
		new binaryen.Module.Function(funcRef).setLocalName(3, "unused");
		assert.strictEqual(funcInfo.getLocalName(3), "unused");
	});

	test("Module#runPassesOnFunction", () => {
		funcRef = mod.functions.add("b-function", binaryen.Type.none, binaryen.Type.i32, [], mod.wasm.i32.add(
			mod.wasm.i32.const(1),
			mod.wasm.i32.const(2),
		));
		assert.strictEqual(mod.functions.count(), 2);
		funcInfo = new binaryen.Module.Function(funcRef);
		mod.functions.remove("a-function");
		assert.strictEqual(mod.functions.count(), 1);

		let bodyExprObj: binaryen.expressions.Expression = binaryen.Expression(funcInfo.body);
		assert.ok(bodyExprObj instanceof binaryen.expressions.Binary);
		assert.partialDeepStrictEqual(bodyExprObj.toJson(), {
			id: binaryen.ExpressionId.Binary,
			type: binaryen.Type.i32,
		});

		assert.ok(mod.validate());
		assert.strictEqual(binaryen.emitText(funcInfo.body), `(i32.add
 (i32.const 1)
 (i32.const 2)
)
`);

		mod.runPassesOnFunction(funcRef, ["precompute"]);

		bodyExprObj = binaryen.Expression(funcInfo.body);
		assert.ok(bodyExprObj instanceof binaryen.expressions.Const);
		assert.partialDeepStrictEqual(bodyExprObj.toJson(), {
			id: binaryen.ExpressionId.Const,
			type: binaryen.Type.i32,
			value: 3,
		});
		assert.strictEqual(binaryen.emitText(funcInfo.body), "(i32.const 3)\n");

		assert.ok(mod.validate());
		assert.strictEqual(mod.emitText(), `(module
 (type $0 (func (result i32)))
 (func $b-function (result i32)
  (i32.const 3)
 )
)
`);
	});

	test("`Module#functions.add` overload using HeapType.", () => {
		const tb = new binaryen.TypeBuilder(1);
		tb.setSignatureType(
			0,
			binaryen.createType([binaryen.Type.i32, binaryen.Type.i32]),
			binaryen.Type.i32,
		);
		const signatureType: binaryen.HeapType = tb.buildAndDispose()[0];
		const funcRef_b = mod.functions.add(
			"b-function",
			signatureType,
			[binaryen.Type.i32, binaryen.Type.f64],
			mod.wasm.local.tee(2, mod.wasm.i32.sub(
				mod.wasm.local.get(0, binaryen.Type.i32),
				mod.wasm.local.get(1, binaryen.Type.i32),
			), binaryen.Type.i32),
		);
		assert.strictEqual(mod.functions.count(), 2);
		const funcInfo_b = new binaryen.Module.Function(funcRef_b);
		assert.partialDeepStrictEqual(funcInfo_b, {
			module: "",
			base: "",
			name: "b-function",
			params: binaryen.createType([binaryen.Type.i32, binaryen.Type.i32]),
			results: binaryen.Type.i32,
			numVars: 2,
			numLocals: 4,
		});
		assert.deepStrictEqual(funcInfo_b.vars, [binaryen.Type.i32, binaryen.Type.f64]);
		assert.strictEqual(funcRef_b, mod.functions.get("b-function"));
		assert.ok(mod.validate());
		assert.strictEqual(mod.emitText(), `(module
 (type $0 (func (param i32 i32) (result i32)))
 (func $a-function (param $0 i32) (param $1 i32) (result i32)
  (local $2 i32)
  (local $3 f64)
  (local.tee $2
   (i32.add
    (local.get $0)
    (local.get $1)
   )
  )
 )
 (func $b-function (param $0 i32) (param $1 i32) (result i32)
  (local $2 i32)
  (local $3 f64)
  (local.tee $2
   (i32.sub
    (local.get $0)
    (local.get $1)
   )
  )
 )
)
`);
	});
});
