# حزمة تسليم وتنفيذ: Engine Architect Pro v2 (المُصلَحة بالكامل)

هذه الوثيقة موجهة للمطور أو للوكيل البرمجي داخل مشروع المحرك، وتحتوي على:
1. **تعليمات التنفيذ المباشرة** (ماذا تفعل بالضبط).
2. **مكان حفظ الملف**.
3. **قواعد الربط الإلزامية** (خاصة لمحرك C++ أو بدون Three.js).
4. **الكود الكامل للنسخة `v2`** (مُصلَح ضد جميع العيوب الـ 16 المذكورة في تقرير الفحص).

---

## 1. تعليمات مباشرة: اعمل إيه بالظبط؟

1. **استبدال النسخة القديمة:** احذف أو عطّل ملف `engine-architect-pro.js` القديم (إن وجد)، وضع بدلاً منه الكود الموجود في القسم (4) بالأسفل باسم:
   - `src/engine/tools/engine-architect-pro-v2.js` (لو المشروع يستخدم Bundler مثل Vite/Webpack)
   - أو `js/engine-architect-pro-v2.js` (لو يعمل في المتصفح مباشرة)
   - احفظ الملف بترميز **UTF-8**.
2. **عدم تشغيله بدون Providers حقيقية:** النسخة `v2` ترفض الافتراضات الصامتة؛ أي مزود غير موصول أو يرجع مصفوفة فارغة سيُعلَّم كـ `no_data` ولن يقول التقرير إن المشهد `clean`.
3. **توفير دوال القياس لبيئة C++ (مهم جداً):** بما أن بيئة التشغيل عندك محرك **C++ بدون Three.js**، يجب تمرير هذه الدوال الثلاث في `providers` عبر الـ Bridge:
   - `getBox(obj)`: ترجع `{ min: {x,y,z}, max: {x,y,z}, intersectsBox(other) }`. بدونها سيُسجّل الفحص `unmeasurable`.
   - `getParts(obj)`: تفكك الموديل لأجزائه (Meshes / Sub-objects) حتى لا يتسبب صندوق موديل طريق واحد ضخم في إنذارات كاذبة.
   - `sampleGroundY(x, z)`: ترجع رقم ارتفاع الأرض الحقيقي أو `null` إذا كان غير معروف (ممنوع إرجاع `0` كقيمة افتراضية).
4. **إعداد الـ `WebGLRenderer` (في حال وجود Canvas):** فعّل `preserveDrawingBuffer: true` لكي تعمل دالة `captureFrameBase64()` بشكل سليم.
5. **تشغيل الفحص أولاً قبل الإصلاح:** استدعِ `architect.auditScene()` وراجع `report.status` و`report.noDataCategories` قبل استدعاء `runPipelineWithGate()`.
6. **تنظيف الواجهة عند إعادة تحميل المشهد:** استدعِ `architect.dispose()` قبل إنشاء نسخة جديدة لتجنب تراكم لوحات المحادثة.

---

## 2. ملخص الإصلاحات الـ 16 المطبّقة في هذا الملف

| # | العيب في التقرير | كيف تم إصلاحه في v2 |
|---|---|---|
| 1 | `no_data` يُحسب كمشهد نظيف | أي مزود مفقود/فارغ يُضاف إلى `noDataCategories` وتكون الحالة `incomplete_no_data` |
| 2 | `sampleGroundY` ترجع `0` | ترجع `null` ويُسجل العنصر كـ `ground_unknown` |
| 3 | التقاطع على صندوق الموديل كله | فحص عبر `_getParts(obj)` مع وسم الصناديق الضخمة (`maxPartExtentMeters`) كـ `uncertain` |
| 4 | `fixGrass` تدفن النجيلة (`y -= 0.3`) | تستخدم `clipGrassToBounds` أو تصغير حوالين المركز حتى يزول التداخل |
| 5 | `fixVehicles` تنزل العربية على النجيلة | لا تنزل العربية إلا إذا كانت على طريق؛ غير ذلك تستخدم `projectVehicleToLane` |
| 6 | `fixBuildings` تدفع 2م بشكل أعمى | تبحث عن أقرب خانة شبكة فارغة في المحورين وترفض أي حركة تصنع تقاطعاً جديداً |
| 7 | `snapshot` لا يتتبع التعديل المدمر | علم `destructive` في الـ snapshot يرفض التراجع غير الممكن |
| 8 | `undoLastSnapshot` ترجع `true` دائماً | تعد العقد المستعادة فعلياً وترجع `{ ok: restored > 0, restored }` |
| 9 | بوابة التراجع تتجاهل الخطورة | تستخدم `weightedScore` (`critical=10, high=5, medium=2, low=1`) |
| 10 | فشل الـ API يشغل كل الإصلاحات | أي فشل API أو رد غير مقروء = `actions: []` (صفر إجراء) |
| 11 | مفتاح الـ API في الـ URL | يُرسل في هيدر `x-goog-api-key` |
| 12 | `_box` تكذب بدون Three.js | ترجع `null` عند غياب `THREE.Box3` أو `getBox` وتُعلّم الفحص `unmeasurable` |
| 13 | `assetRules` كود ميت | مفعّلة داخل `auditScene` لفحص `originMinX`, `originYZero`, `frontFacadeZZero` |
| 14 | لا يوجد teardown للبانل | إضافة `dispose()` لحذف العنصر وكل الـ event listeners |
| 15 | `_parseJson` جشعة | استبدالها بـ `_parseJsonBalanced` لقراءة أول كائن JSON متوازن بدقة |
| 16 | `captureMultiAngle` تلوث الكاميرا | حفظ واستعادة كاملة لمصفوفات الكاميرا ودعم `renderTarget` اختياري |

---

## 3. مثال الربط في ملف تشغيل المحرك (`main.js` أو الـ Bridge)

```javascript
import { EngineArchitectPro } from "./engine/tools/engine-architect-pro-v2.js";

// مثال تنظيف أي نسخة سابقة عند إعادة بناء المشهد
if (window.architect) {
  window.architect.dispose();
}

window.architect = new EngineArchitectPro({
  scene,
  camera,
  renderer,
  profile: "gta_urban_ref",
  apiKey: "", // اختياري: يوضع في بيئة تطوير محلية فقط ويُرسل في الهيدر
  providers: {
    getRoads: () => window.gameRoads || [],
    getSidewalks: () => window.gameSidewalks || [],
    getGrassMeshes: () => window.gameGrass || [],
    getBuildings: () => window.gameBuildings || [],
    getVehicles: () => window.gameVehicles || [],
    getPedestrians: () => window.gamePedestrians || [],
    sampleGroundY: (x, z) =>
      typeof window.getTerrainHeightAt === "function"
        ? window.getTerrainHeightAt(x, z)
        : null,
    // مهم جداً لمحرك C++ (بديل Three.js):
    getBox: (obj) => (typeof window.getNativeBox === "function" ? window.getNativeBox(obj) : null),
    getParts: (obj) => (typeof window.getNativeParts === "function" ? window.getNativeParts(obj) : [obj]),
  },
});

// فحص أولي بدون أي تعديل تلقائي على المشهد
const report = window.architect.auditScene("startup_check");
console.log(report);
```

---

## 4. الكود الكامل: `engine-architect-pro-v2.js`

```javascript
/**
 * Engine Architect Pro v2 (Patched against all 16 audit findings)
 * Works safely in Three.js or non-Three.js (e.g. C++ bridge) environments.
 */

export const BENCHMARK_PROFILES = {
  gta_urban_ref: {
    name: "GTA-Style Urban Reference (v2)",
    gridMeters: 1,
    maxBuildingGroundDelta: 0.05,
    maxVehicleGroundDelta: 0.08,
    maxPartExtentMeters: 80,
    requireSidewalkForPedestrians: true,
    roadPriorityOverGrass: true,
    assetRules: {
      originMinX: true,
      originYZero: true,
      frontFacadeZZero: true,
    },
  },
  mobile_3km_strict: {
    name: "Mobile 3KM Strict QA (v2)",
    gridMeters: 1,
    maxBuildingGroundDelta: 0.03,
    maxVehicleGroundDelta: 0.05,
    maxPartExtentMeters: 60,
    requireSidewalkForPedestrians: true,
    roadPriorityOverGrass: true,
    assetRules: {
      originMinX: true,
      originYZero: true,
      frontFacadeZZero: true,
    },
  },
};

const SEVERITY_WEIGHT = {
  critical: 10,
  high: 5,
  medium: 2,
  low: 1,
  uncertain: 0,
};

export class EngineArchitectPro {
  constructor(options) {
    const {
      scene,
      camera,
      renderer,
      apiKey = "",
      model = "gemini-2.5-flash",
      profile = "gta_urban_ref",
      providers = {},
      container = typeof document !== "undefined" ? document.body : null,
    } = options;

    if (!scene || !camera || !renderer) {
      throw new Error("EngineArchitectPro requires { scene, camera, renderer }.");
    }

    this.scene = scene;
    this.camera = camera;
    this.renderer = renderer;
    this.apiKey = apiKey;
    this.model = model;
    this.profile = BENCHMARK_PROFILES[profile] || BENCHMARK_PROFILES.gta_urban_ref;

    this.providers = {
      getRoads: providers.getRoads || null,
      getSidewalks: providers.getSidewalks || null,
      getGrassMeshes: providers.getGrassMeshes || null,
      getBuildings: providers.getBuildings || null,
      getVehicles: providers.getVehicles || null,
      getPedestrians: providers.getPedestrians || null,
      sampleGroundY: providers.sampleGroundY || null,
      getLayerIdAt: providers.getLayerIdAt || null,
      getBox: providers.getBox || null,
      getParts: providers.getParts || null,
      clipGrassToBounds: providers.clipGrassToBounds || null,
      projectVehicleToLane: providers.projectVehicleToLane || null,
      clampPedestrianToSidewalk: providers.clampPedestrianToSidewalk || null,
    };

    this.snapshots = [];
    this.auditLogs = [];
    this.ui = null;
    this._listeners = [];

    if (container) this.mount(container);
  }

  captureFrameBase64() {
    this.renderer.render(this.scene, this.camera);
    const dataUrl = this.renderer.domElement.toDataURL("image/png");
    return dataUrl.replace(/^data:image\/png;base64,/, "");
  }

  captureMultiAngle(offsets = [[0, 0, 0], [18, 12, 18], [-18, 12, 18]], renderTarget = null) {
    const cam = this.camera;
    const saved = {
      pos: cam.position.clone(),
      quat: cam.quaternion ? cam.quaternion.clone() : null,
      rot: cam.rotation ? cam.rotation.clone() : null,
      proj: cam.projectionMatrix ? cam.projectionMatrix.clone() : null,
      target: this.renderer.getRenderTarget ? this.renderer.getRenderTarget() : null,
    };

    const frames = [];
    try {
      if (renderTarget && this.renderer.setRenderTarget) {
        this.renderer.setRenderTarget(renderTarget);
      }
      for (const [dx, dy, dz] of offsets) {
        cam.position.set(saved.pos.x + dx, saved.pos.y + dy, saved.pos.z + dz);
        if (cam.parent && cam.parent.updateMatrixWorld) cam.parent.updateMatrixWorld(true);
        cam.updateMatrixWorld(true);
        if (cam.updateProjectionMatrix) cam.updateProjectionMatrix();
        frames.push(this.captureFrameBase64());
      }
    } finally {
      cam.position.copy(saved.pos);
      if (saved.quat && cam.quaternion) cam.quaternion.copy(saved.quat);
      if (saved.rot && cam.rotation) cam.rotation.copy(saved.rot);
      if (saved.proj && cam.projectionMatrix) cam.projectionMatrix.copy(saved.proj);
      if (cam.parent && cam.parent.updateMatrixWorld) cam.parent.updateMatrixWorld(true);
      cam.updateMatrixWorld(true);
      if (this.renderer.setRenderTarget) this.renderer.setRenderTarget(saved.target);
    }
    return frames;
  }

  auditScene(label = "audit") {
    const p = this.profile;
    const report = {
      timestamp: new Date().toISOString(),
      label,
      profile: p.name,
      status: "clean",
      noDataCategories: [],
      summary: {
        grass: 0,
        buildings: 0,
        vehicles: 0,
        pedestrians: 0,
        uncertain: 0,
        unmeasurable: 0,
        total: 0,
        weightedScore: 0,
      },
      findings: {
        grass: [],
        buildings: [],
        vehicles: [],
        pedestrians: [],
      },
    };

    const readList = (key, fn) => {
      if (typeof fn !== "function") {
        report.noDataCategories.push(key);
        return null;
      }
      const list = fn();
      if (!Array.isArray(list) || list.length === 0) {
        report.noDataCategories.push(key);
        return null;
      }
      return list;
    };

    const roads = readList("roads", this.providers.getRoads);
    const sidewalks = readList("sidewalks", this.providers.getSidewalks);
    const grassMeshes = readList("grass", this.providers.getGrassMeshes);
    const buildings = readList("buildings", this.providers.getBuildings);
    const vehicles = readList("vehicles", this.providers.getVehicles);
    const pedestrians = readList("pedestrians", this.providers.getPedestrians);

    const record = (bucket, item) => {
      report.findings[bucket].push(item);
      if (item.severity === "uncertain") report.summary.uncertain++;
      if (item.unmeasurable) report.summary.unmeasurable++;
      report.summary.weightedScore += SEVERITY_WEIGHT[item.severity] || 0;
    };

    const testOverlap = (objA, listB) => {
      if (!listB) return { hit: false, uncertain: false, unmeasurable: true };
      const partsA = this._getParts(objA);
      let anyHit = false;
      let anyUncertain = false;
      let anyUnmeasurable = false;

      for (const pa of partsA) {
        const boxA = this._box(pa);
        if (!boxA) {
          anyUnmeasurable = true;
          continue;
        }
        for (const objB of listB) {
          for (const pb of this._getParts(objB)) {
            const boxB = this._box(pb);
            if (!boxB) {
              anyUnmeasurable = true;
              continue;
            }
            if (boxA.intersectsBox(boxB)) {
              const tooBig = this._isBoxOversized(boxA) || this._isBoxOversized(boxB);
              if (tooBig) anyUncertain = true;
              else anyHit = true;
            }
          }
        }
      }
      return { hit: anyHit, uncertain: anyUncertain && !anyHit, unmeasurable: anyUnmeasurable };
    };

    if (grassMeshes) {
      for (const g of grassMeshes) {
        const reasons = [];
        let severity = "high";
        let unmeasurable = false;

        const swHit = testOverlap(g, sidewalks);
        const rdHit = testOverlap(g, roads);
        if (swHit.hit) reasons.push("grass_overlaps_sidewalk");
        if (rdHit.hit) reasons.push("grass_overlaps_road");
        if (swHit.uncertain || rdHit.uncertain) {
          reasons.push("oversized_box_uncertain");
          severity = "uncertain";
        }
        if (swHit.unmeasurable || rdHit.unmeasurable) unmeasurable = true;

        if (typeof this.providers.getLayerIdAt === "function") {
          const layer = this.providers.getLayerIdAt(g.position.x, g.position.z);
          if (layer === "road" || layer === "sidewalk") {
            reasons.push(`layer_conflict_${layer}`);
            severity = "high";
          }
        }
        if (reasons.length || unmeasurable) {
          record("grass", { id: g.name || g.uuid, reasons, severity, unmeasurable });
        }
      }
    }

    if (buildings) {
      for (const b of buildings) {
        const box = this._box(b);
        const reasons = [];
        let severity = "high";
        let unmeasurable = false;

        if (!box) {
          reasons.push("unmeasurable_box");
          unmeasurable = true;
        } else {
          const groundY = this._sampleGround(b.position.x, b.position.z);
          if (groundY === null) {
            reasons.push("ground_unknown");
            severity = "uncertain";
          } else if (Math.abs(box.min.y - groundY) > p.maxBuildingGroundDelta) {
            reasons.push("building_floating_or_sunk");
          }

          if (p.assetRules) {
            if (p.assetRules.originMinX && Math.abs(box.min.x - b.position.x) > 0.05) {
              reasons.push("asset_rule_origin_min_x");
            }
            if (p.assetRules.originYZero && Math.abs(box.min.y - b.position.y) > 0.05) {
              reasons.push("asset_rule_origin_y_zero");
            }
            if (p.assetRules.frontFacadeZZero && Math.abs(box.max.z - b.position.z) > 0.05) {
              reasons.push("asset_rule_front_z_zero");
            }
          }
        }

        if (
          Math.abs(b.position.x % p.gridMeters) > 0.05 ||
          Math.abs(b.position.z % p.gridMeters) > 0.05
        ) {
          reasons.push("off_grid_1m");
        }

        const swHit = testOverlap(b, sidewalks);
        const rdHit = testOverlap(b, roads);
        if (swHit.hit) reasons.push("building_intersects_sidewalk");
        if (rdHit.hit) reasons.push("building_intersects_road");
        if ((swHit.uncertain || rdHit.uncertain) && !swHit.hit && !rdHit.hit) {
          reasons.push("oversized_box_uncertain");
          if (severity === "high" && reasons.length === 1) severity = "uncertain";
        }
        if (reasons.length || unmeasurable) {
          record("buildings", { id: b.name || b.uuid, reasons, severity, unmeasurable });
        }
      }
    }

    if (vehicles) {
      for (const v of vehicles) {
        const box = this._box(v);
        const reasons = [];
        let severity = "medium";
        let unmeasurable = false;

        if (!box) {
          reasons.push("unmeasurable_box");
          unmeasurable = true;
        } else {
          const groundY = this._sampleGround(v.position.x, v.position.z);
          if (groundY === null) {
            reasons.push("ground_unknown");
            severity = "uncertain";
          } else if (Math.abs(box.min.y - groundY) > p.maxVehicleGroundDelta) {
            reasons.push("vehicle_not_on_ground");
          }
        }

        const onRoad = testOverlap(v, roads);
        if (roads && !onRoad.hit && !onRoad.uncertain) {
          reasons.push("vehicle_off_road");
          severity = "high";
        }
        const swHit = testOverlap(v, sidewalks);
        if (swHit.hit) {
          reasons.push("vehicle_on_sidewalk");
          severity = "high";
        }
        if (reasons.length || unmeasurable) {
          record("vehicles", { id: v.name || v.uuid, reasons, severity, unmeasurable });
        }
      }
    }

    if (pedestrians && p.requireSidewalkForPedestrians) {
      for (const ped of pedestrians) {
        const swHit = testOverlap(ped, sidewalks);
        if (swHit.unmeasurable) {
          record("pedestrians", {
            id: ped.name || ped.uuid,
            reasons: ["unmeasurable_box"],
            severity: "uncertain",
            unmeasurable: true,
          });
        } else if (!swHit.hit && !swHit.uncertain) {
          record("pedestrians", {
            id: ped.name || ped.uuid,
            reasons: ["pedestrian_outside_sidewalk"],
            severity: "medium",
            unmeasurable: false,
          });
        }
      }
    }

    report.summary.grass = report.findings.grass.length;
    report.summary.buildings = report.findings.buildings.length;
    report.summary.vehicles = report.findings.vehicles.length;
    report.summary.pedestrians = report.findings.pedestrians.length;
    report.summary.total =
      report.summary.grass +
      report.summary.buildings +
      report.summary.vehicles +
      report.summary.pedestrians;

    if (report.summary.total > 0) report.status = "issues";
    else if (report.noDataCategories.length > 0) report.status = "incomplete_no_data";
    else report.status = "clean";

    this.auditLogs.push(report);
    if (this.auditLogs.length > 50) this.auditLogs.shift();
    return report;
  }

  exportAuditJSON() {
    return JSON.stringify({ profile: this.profile, logs: this.auditLogs }, null, 2);
  }

  takeSnapshot(label = "snap", destructive = false) {
    const nodes = [];
    if (this.scene && typeof this.scene.traverse === "function") {
      this.scene.traverse((obj) => {
        if (obj.isMesh || obj.isGroup) {
          nodes.push({
            uuid: obj.uuid,
            pos: obj.position.toArray(),
            rot: obj.rotation.toArray(),
            scale: obj.scale.toArray(),
          });
        }
      });
    }
    const snap = { id: `${label}_${Date.now()}`, destructive, nodes };
    this.snapshots.push(snap);
    if (this.snapshots.length > 20) this.snapshots.shift();
    return snap.id;
  }

  undoLastSnapshot() {
    const snap = this.snapshots.pop();
    if (!snap) return { ok: false, restored: 0, reason: "no_snapshot" };
    if (snap.destructive) {
      return { ok: false, restored: 0, reason: "destructive_geometry_cannot_undo" };
    }
    const map = new Map(snap.nodes.map((n) => [n.uuid, n]));
    let restored = 0;
    if (this.scene && typeof this.scene.traverse === "function") {
      this.scene.traverse((obj) => {
        const saved = map.get(obj.uuid);
        if (saved) {
          obj.position.fromArray(saved.pos);
          obj.rotation.fromArray(saved.rot.slice(0, 3));
          obj.scale.fromArray(saved.scale);
          obj.updateMatrixWorld(true);
          restored++;
        }
      });
    }
    return { ok: restored > 0, restored, reason: restored > 0 ? "restored" : "no_matching_nodes" };
  }

  runPipelineWithGate(actions = ["fix_grass", "fix_buildings", "fix_vehicles", "fix_pedestrians"]) {
    const before = this.auditScene("before_pipeline");
    const isDestructive = actions.includes("fix_grass") && typeof this.providers.clipGrassToBounds === "function";
    const snapId = this.takeSnapshot("pipeline_gate", isDestructive);
    const executed = {};

    for (const act of actions) {
      if (act === "fix_grass") executed.fix_grass = this.fixGrass();
      if (act === "fix_buildings") executed.fix_buildings = this.fixBuildings();
      if (act === "fix_vehicles") executed.fix_vehicles = this.fixVehicles();
      if (act === "fix_pedestrians") executed.fix_pedestrians = this.fixPedestrians();
    }

    const after = this.auditScene("after_pipeline");
    const degraded = after.summary.weightedScore > before.summary.weightedScore;
    let rolledBack = false;
    if (degraded && !isDestructive) {
      rolledBack = this.undoLastSnapshot().ok;
    }

    return {
      snapshotId: snapId,
      before: before.summary,
      after: rolledBack ? before.summary : after.summary,
      executed,
      rolledBack,
      degraded,
      destructive: isDestructive,
    };
  }

  fixGrass() {
    const grassMeshes = this.providers.getGrassMeshes ? this.providers.getGrassMeshes() : [];
    const sidewalks = this.providers.getSidewalks ? this.providers.getSidewalks() : [];
    const roads = this.providers.getRoads ? this.providers.getRoads() : [];
    let count = 0;

    for (const g of grassMeshes) {
      if (typeof this.providers.clipGrassToBounds === "function") {
        this.providers.clipGrassToBounds(g, roads, sidewalks);
        count++;
        continue;
      }
      const obstacles = [...sidewalks, ...roads];
      let iter = 0;
      while (iter < 6) {
        const gBox = this._box(g);
        if (!gBox) break;
        const hit = obstacles.some((o) => {
          const oBox = this._box(o);
          return oBox && gBox.intersectsBox(oBox);
        });
        if (!hit) break;
        g.scale.set(g.scale.x * 0.9, g.scale.y, g.scale.z * 0.9);
        g.updateMatrixWorld(true);
        iter++;
      }
      if (iter > 0) count++;
    }
    return count;
  }

  fixBuildings() {
    const grid = this.profile.gridMeters;
    const buildings = this.providers.getBuildings ? this.providers.getBuildings() : [];
    const sidewalks = this.providers.getSidewalks ? this.providers.getSidewalks() : [];
    const roads = this.providers.getRoads ? this.providers.getRoads() : [];
    const obstacles = [...sidewalks, ...roads];
    let count = 0;

    for (const b of buildings) {
      const orig = b.position.clone();
      b.position.x = Math.round(b.position.x / grid) * grid;
      b.position.z = Math.round(b.position.z / grid) * grid;
      b.updateMatrixWorld(true);

      const groundY = this._sampleGround(b.position.x, b.position.z);
      const box = this._box(b);
      if (groundY !== null && box) {
        b.position.y += groundY - box.min.y;
        b.updateMatrixWorld(true);
      }

      const collides = () => {
        const bb = this._box(b);
        if (!bb) return false;
        const hitEnv = obstacles.some((o) => {
          const ob = this._box(o);
          return ob && !this._isBoxOversized(ob) && bb.intersectsBox(ob);
        });
        const hitBldg = buildings.some((other) => {
          if (other === b) return false;
          const ob = this._box(other);
          return ob && bb.intersectsBox(ob);
        });
        return hitEnv || hitBldg;
      };

      if (collides()) {
        let placed = false;
        const candidates = [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [-1, 1], [1, -1], [-1, -1]];
        for (let r = 1; r <= 4 && !placed; r++) {
          for (const [dx, dz] of candidates) {
            b.position.x = Math.round((orig.x + dx * r * grid) / grid) * grid;
            b.position.z = Math.round((orig.z + dz * r * grid) / grid) * grid;
            b.updateMatrixWorld(true);
            if (!collides()) {
              placed = true;
              break;
            }
          }
        }
        if (!placed) {
          b.position.copy(orig);
          b.updateMatrixWorld(true);
        } else {
          count++;
        }
      } else {
        count++;
      }
    }
    return count;
  }

  fixVehicles() {
    const vehicles = this.providers.getVehicles ? this.providers.getVehicles() : [];
    const roads = this.providers.getRoads ? this.providers.getRoads() : [];
    let count = 0;

    for (const v of vehicles) {
      const box = this._box(v);
      if (!box) continue;
      const onRoad = roads.some((r) => {
        const rb = this._box(r);
        return rb && !this._isBoxOversized(rb) && box.intersectsBox(rb);
      });

      if (!onRoad) {
        if (typeof this.providers.projectVehicleToLane === "function") {
          this.providers.projectVehicleToLane(v, roads);
          count++;
        }
        continue;
      }

      const groundY = this._sampleGround(v.position.x, v.position.z);
      if (groundY !== null) {
        v.position.y += groundY - box.min.y;
        v.updateMatrixWorld(true);
        count++;
      }
    }
    return count;
  }

  fixPedestrians() {
    const pedestrians = this.providers.getPedestrians ? this.providers.getPedestrians() : [];
    const sidewalks = this.providers.getSidewalks ? this.providers.getSidewalks() : [];
    let count = 0;
    if (!sidewalks.length) return 0;

    for (const ped of pedestrians) {
      if (typeof this.providers.clampPedestrianToSidewalk === "function") {
        this.providers.clampPedestrianToSidewalk(ped, sidewalks);
        count++;
        continue;
      }
      let best = sidewalks[0];
      let bestDist = Infinity;
      for (const sw of sidewalks) {
        const d = ped.position.distanceToSquared(sw.position);
        if (d < bestDist) {
          bestDist = d;
          best = sw;
        }
      }
      const box = this._box(best);
      if (!box) continue;
      ped.position.x = Math.min(Math.max(ped.position.x, box.min.x + 0.5), box.max.x - 0.5);
      ped.position.z = Math.min(Math.max(ped.position.z, box.min.z + 0.5), box.max.z - 0.5);
      const gy = this._sampleGround(ped.position.x, ped.position.z);
      if (gy !== null) ped.position.y = gy;
      ped.updateMatrixWorld(true);
      count++;
    }
    return count;
  }

  async sendPrompt(userText) {
    this._log("user", userText);
    const audit = this.auditScene("pre_prompt");
    const frame = this.captureFrameBase64();

    if (!this.apiKey) {
      const res = this.runPipelineWithGate();
      this._log(
        "bot",
        `تشغيل محلي:\nالحالة: ${audit.status}\nالوزن: ${res.before.weightedScore} ← ${res.after.weightedScore} | تراجع: ${res.rolledBack ? "نعم" : "لا"}`
      );
      return res;
    }

    const url = `https://generativelanguage.googleapis.com/v1beta/models/${encodeURIComponent(
      this.model
    )}:generateContent`;

    const prompt = [
      "أنت مهندس بصري ومعماري وفني لمحرك ألعاب.",
      `الملف المرجعي: ${this.profile.name}`,
      `طلب المستخدم: ${userText}`,
      `تقرير الفحص: ${JSON.stringify(audit.summary)}`,
      'اختر الأدوات من ["fix_grass","fix_buildings","fix_vehicles","fix_pedestrians"] فقط.',
      'أجب بـ JSON فقط: {"actions":[],"diagnosis":"..."}',
    ].join("\n");

    let parsed = null;
    try {
      const resp = await fetch(url, {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          "x-goog-api-key": this.apiKey,
        },
        body: JSON.stringify({
          contents: [
            {
              role: "user",
              parts: [
                { text: prompt },
                { inlineData: { mimeType: "image/png", data: frame } },
              ],
            },
          ],
        }),
      });
      if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
      const data = await resp.json();
      const raw = data?.candidates?.[0]?.content?.parts?.[0]?.text || "";
      parsed = this._parseJsonBalanced(raw);
    } catch (err) {
      this._log("bot", `تعذّر الاتصال بالنموذج (${err.message}). لم يتم تنفيذ أي تعديل.`);
      return { executed: {}, skipped: true, reason: err.message };
    }

    const actions = Array.isArray(parsed?.actions) ? parsed.actions : [];
    if (!actions.length) {
      this._log("bot", "لم يرجع النموذج إجراءات صالحة. لم يتم تنفيذ أي تعديل.");
      return { executed: {}, skipped: true, reason: "empty_actions" };
    }

    const result = this.runPipelineWithGate(actions);
    this._log(
      "bot",
      `${parsed.diagnosis || "تم التنفيذ."}\nالأدوات: ${actions.join(", ")}\nالوزن: ${result.before.weightedScore} ← ${result.after.weightedScore}`
    );
    return result;
  }

  mount(container) {
    this.dispose();
    const el = document.createElement("div");
    el.style.cssText = `
      position:fixed;top:12px;right:12px;width:340px;max-height:78vh;
      display:flex;flex-direction:column;gap:8px;padding:10px;z-index:9999;
      background:rgba(15,23,42,0.94);color:#f8fafc;border:1px solid #334155;
      border-radius:10px;font-family:system-ui,sans-serif;font-size:12px;direction:rtl;
    `;
    el.innerHTML = `
      <div style="display:flex;justify-content:space-between;align-items:center;font-weight:700;">
        <span>Engine Architect Pro v2</span>
        <div style="display:flex;gap:4px;">
          <button data-a="audit" style="padding:3px 6px;cursor:pointer;">فحص</button>
          <button data-a="fix" style="padding:3px 6px;cursor:pointer;">إصلاح</button>
          <button data-a="undo" style="padding:3px 6px;cursor:pointer;">تراجع</button>
          <button data-a="export" style="padding:3px 6px;cursor:pointer;">JSON</button>
        </div>
      </div>
      <div data-role="log" style="flex:1;overflow:auto;display:flex;flex-direction:column;gap:6px;background:#020617;padding:8px;border-radius:6px;min-height:150px;"></div>
      <form data-role="form" style="display:flex;gap:6px;">
        <input type="text" placeholder="اطلب فحص أو تعديل..." style="flex:1;padding:6px;border-radius:6px;border:1px solid #475569;background:#1e293b;color:#fff;" />
        <button type="submit" style="padding:6px 10px;cursor:pointer;">إرسال</button>
      </form>
    `;

    const logEl = el.querySelector('[data-role="log"]');
    const formEl = el.querySelector('[data-role="form"]');
    const inputEl = formEl.querySelector("input");

    const on = (target, type, fn) => {
      target.addEventListener(type, fn);
      this._listeners.push(() => target.removeEventListener(type, fn));
    };

    on(el.querySelector('[data-a="audit"]'), "click", () => {
      const r = this.auditScene("manual_audit");
      this._log(
        "bot",
        `الحالة: ${r.status} | الأخطاء: ${r.summary.total} (وزن=${r.summary.weightedScore})${
          r.noDataCategories.length ? ` | بلا بيانات: ${r.noDataCategories.join(",")}` : ""
        }`
      );
    });
    on(el.querySelector('[data-a="fix"]'), "click", () => this.sendPrompt("فحص وتصحيح شامل"));
    on(el.querySelector('[data-a="undo"]'), "click", () => {
      const res = this.undoLastSnapshot();
      this._log("bot", res.ok ? `تم التراجع (${res.restored} عقدة).` : `فشل التراجع: ${res.reason}`);
    });
    on(el.querySelector('[data-a="export"]'), "click", () => {
      const blob = new Blob([this.exportAuditJSON()], { type: "application/json" });
      const a = document.createElement("a");
      a.href = URL.createObjectURL(blob);
      a.download = "engine-architect-audit-v2.json";
      a.click();
      URL.revokeObjectURL(a.href);
    });
    on(formEl, "submit", (e) => {
      e.preventDefault();
      const t = inputEl.value.trim();
      if (!t) return;
      inputEl.value = "";
      this.sendPrompt(t);
    });

    container.appendChild(el);
    this.ui = { el, logEl };
  }

  dispose() {
    for (const off of this._listeners) off();
    this._listeners = [];
    if (this.ui?.el?.parentNode) this.ui.el.parentNode.removeChild(this.ui.el);
    this.ui = null;
  }

  _log(who, text) {
    if (!this.ui) return;
    const item = document.createElement("div");
    item.style.cssText = `padding:6px 8px;border-radius:6px;white-space:pre-line;background:${
      who === "user" ? "#1d4ed8" : "#334155"
    };`;
    item.textContent = text;
    this.ui.logEl.appendChild(item);
    this.ui.logEl.scrollTop = this.ui.logEl.scrollHeight;
  }

  _sampleGround(x, z) {
    if (typeof this.providers.sampleGroundY !== "function") return null;
    const val = this.providers.sampleGroundY(x, z);
    return typeof val === "number" && Number.isFinite(val) ? val : null;
  }

  _getParts(obj) {
    if (typeof this.providers.getParts === "function") return this.providers.getParts(obj);
    if (obj && obj.isMesh) return [obj];
    if (obj && typeof obj.traverse === "function") {
      const parts = [];
      obj.traverse((c) => {
        if (c.isMesh) parts.push(c);
      });
      return parts.length ? parts : [obj];
    }
    return [obj];
  }

  _box(obj) {
    if (typeof this.providers.getBox === "function") return this.providers.getBox(obj);
    if (typeof THREE !== "undefined" && THREE.Box3) {
      return new THREE.Box3().setFromObject(obj);
    }
    return null;
  }

  _isBoxOversized(box) {
    if (!box || !box.max || !box.min) return false;
    const dx = Math.abs(box.max.x - box.min.x);
    const dz = Math.abs(box.max.z - box.min.z);
    return Math.max(dx, dz) > this.profile.maxPartExtentMeters;
  }

  _parseJsonBalanced(raw) {
    if (!raw || typeof raw !== "string") return null;
    const start = raw.indexOf("{");
    if (start === -1) return null;
    let depth = 0;
    let inString = false;
    let escape = false;
    for (let i = start; i < raw.length; i++) {
      const ch = raw[i];
      if (escape) {
        escape = false;
        continue;
      }
      if (ch === "\\" && inString) {
        escape = true;
        continue;
      }
      if (ch === '"') {
        inString = !inString;
        continue;
      }
      if (inString) continue;
      if (ch === "{") depth++;
      else if (ch === "}") {
        depth--;
        if (depth === 0) {
          try {
            return JSON.parse(raw.slice(start, i + 1));
          } catch {
            return null;
          }
        }
      }
    }
    return null;
  }
}
```
