import { setupTeachingWidgets } from "./teaching.js";

function readChartColors() {
  const styles = getComputedStyle(document.documentElement);
  const read = (name) => styles.getPropertyValue(name).trim();
  return {
    bg: read("--bg"),
    surface: read("--surface"),
    ink: read("--ink"),
    ink2: read("--ink-2"),
    line: read("--line"),
    layer1: read("--s-layer1"),
    layer2: read("--s-layer2"),
    router: read("--s-router"),
    spec: read("--s-spec"),
    measured: read("--s-measured"),
    baseline: read("--s-baseline"),
    bad: read("--s-bad"),
  };
}

let chartColors = readChartColors();

const SVG_WIDTH = 640;
const SVG_HEIGHT = 350;

const $ = (selector) => document.querySelector(selector);
const svg = d3.select("#visual");
const graphChoice = $("#graph-choice");
const algorithmChoice = $("#algorithm-choice");
const routerThreads = $("#router-threads");
const benchmarkControls = $("#benchmark-controls");
const routerControls = $("#router-controls");
const layoutControls = $("#layout-controls");
const sourceList = $("#source-list");
let data;
let currentDataset = "in-sample";
let currentLayout = "dense";
let currentStep = "architecture";
let currentGraph = "";
let currentAlgorithm = "bfs";
let frontierMode = "push";
let frontierNodes = new Set(["A"]);
let visitedNodes = new Set();
let activeFrontierEdges = new Set();
let frontierTimer = null;
let siteDatasets;
let teachingWidgets;

const frontierGraph = {
  nodes: [
    { id: "A", x: 90, y: 230 },
    { id: "B", x: 225, y: 130 },
    { id: "C", x: 225, y: 330 },
    { id: "D", x: 365, y: 85 },
    { id: "E", x: 365, y: 195 },
    { id: "F", x: 365, y: 305 },
    { id: "G", x: 510, y: 120 },
    { id: "H", x: 510, y: 240 },
    { id: "I", x: 510, y: 350 },
    { id: "J", x: 670, y: 230 },
  ],
  edges: [
    ["A", "B"], ["A", "C"],
    ["B", "D"], ["B", "E"],
    ["C", "E"], ["C", "F"],
    ["D", "G"], ["E", "G"], ["E", "H"],
    ["F", "H"], ["F", "I"],
    ["G", "J"], ["H", "J"], ["I", "J"],
  ],
};

const pagerankGraph = {
  nodes: [
    { id: "A", x: 95, y: 210 },
    { id: "B", x: 255, y: 100 },
    { id: "C", x: 255, y: 320 },
    { id: "D", x: 440, y: 100 },
    { id: "E", x: 440, y: 320 },
    { id: "F", x: 625, y: 210 },
  ],
  edges: [
    ["A", "B"], ["A", "C"],
    ["B", "C"], ["B", "D"],
    ["C", "A"], ["C", "D"],
    ["D", "A"], ["D", "E"],
    ["E", "B"], ["E", "F"],
    ["F", "A"], ["F", "E"],
  ],
};

// Match the PRDelta defaults; this graph is only a teaching example.
const PAGERANK_DAMPING = 0.85;
const PAGERANK_EPSILON = 1e-7;
const PAGERANK_MAX_ITERATIONS = 100;
let pagerankState;
let pagerankTimer = null;

const formatNumber = (value, digits = 2) =>
  d3.format(`,.${digits}f`)(value);
const threadLabel = (threads) =>
  `${threads} ${threads === 1 ? "thread" : "threads"}`;

function showLoadError(error) {
  const notice = document.createElement("p");
  notice.className = "load-error";
  notice.setAttribute("role", "alert");
  notice.textContent = `The study data could not be loaded: ${error.message}`;
  document.querySelector("main").prepend(notice);
}

function getGraph(graphId) {
  return data.graphs.find((graph) => graph.id === graphId);
}

function routerColor(routerId) {
  const id = routerId.toLowerCase();
  if (id.includes("measured")) return chartColors.measured;
  if (id.includes("spec")) return chartColors.spec;
  if (id.includes("v3")) return chartColors.router;
  return chartColors.baseline;
}

function layerColor(layer) {
  return layer === "L1" ? chartColors.layer1 : chartColors.layer2;
}

function markerType(key) {
  return {
    "bfs-L1": d3.symbolCircle,
    "bfs-L2": d3.symbolSquare,
    "prdelta-L1": d3.symbolTriangle,
    "prdelta-L2": d3.symbolDiamond,
  }[key];
}

function setOptions(select, options, selectedValue) {
  select.replaceChildren(
    ...options.map(({ value, label }) => {
      const option = document.createElement("option");
      option.value = value;
      option.textContent = label;
      return option;
    }),
  );
  if (options.some((option) => option.value === selectedValue)) {
    select.value = selectedValue;
  }
}

function graphOptions(dataset) {
  return data.graphs
    .filter((graph) => graph.dataset === dataset)
    .map((graph) => ({
      value: graph.id,
      label: `${graph.label} · ${d3.format(",")(graph.nodes)} vertices`,
    }));
}

function initializeControls() {
  currentGraph = data.graphs.find((graph) => graph.label === "R-MAT")?.id || data.graphs[0]?.id || "";
  setOptions(graphChoice, graphOptions("in-sample"), currentGraph);
  setOptions(
    algorithmChoice,
    data.algorithms.map((algorithm) => ({
      value: algorithm.id,
      label: algorithm.label,
    })),
    currentAlgorithm,
  );
  setOptions(
    routerThreads,
    data.threads.map((threads) => ({
      value: String(threads),
      label: `p = ${threads}`,
    })),
    String(data.threads.at(-1)),
  );

  graphChoice.addEventListener("change", () => {
    currentGraph = graphChoice.value;
    drawCurrentStep();
  });
  algorithmChoice.addEventListener("change", () => {
    currentAlgorithm = algorithmChoice.value;
    drawCurrentStep();
  });
  routerThreads.addEventListener("change", drawCurrentStep);

  document.querySelectorAll("[data-dataset]").forEach((button) => {
    button.addEventListener("click", () => {
      currentDataset = button.dataset.dataset;
      document.querySelectorAll("[data-dataset]").forEach((item) => {
        item.setAttribute("aria-pressed", String(item === button));
      });
      const options = graphOptions(currentDataset);
      currentGraph = options[0]?.value || "";
      setOptions(graphChoice, options, currentGraph);
      drawCurrentStep();
    });
  });

  document.querySelectorAll("[data-layout]").forEach((button) => {
    button.addEventListener("click", () => {
      currentLayout = button.dataset.layout;
      document.querySelectorAll("[data-layout]").forEach((item) => {
        item.setAttribute("aria-pressed", String(item === button));
      });
      drawLayout();
    });
  });
}

function setVisualText(title, description, caption, kicker = "The moving picture") {
  $("#visual-kicker").textContent = kicker;
  $("#visual-title").textContent = title;
  $("#visual-description").textContent = description;
  $("#visual-caption").textContent = caption;
}

function clearChart(description) {
  svg.selectAll("*").remove();
  svg
    .attr("viewBox", `0 0 ${SVG_WIDTH} ${SVG_HEIGHT}`)
    .attr("aria-label", description)
    .attr("role", "img");
  const displayWidth = svg.node().getBoundingClientRect().width || SVG_WIDTH;
  const unitScale = SVG_WIDTH / displayWidth;
  svg
    .style("--chart-font-size", `${11 * unitScale}px`)
    .style("--chart-title-font-size", `${13 * unitScale}px`)
    .style("--chart-value-font-size", `${11 * unitScale}px`);
  svg.append("title").text($("#visual-title").textContent);
  svg.append("desc").text(description);
}

function setChartSummary(text) {
  $("#chart-summary").textContent = text;
}

function wrapText(selection, width, lineHeight = 1.25) {
  selection.each(function wrap() {
    const text = d3.select(this);
    const words = text.text().split(/\s+/).reverse();
    const x = text.attr("x") || 0;
    const y = text.attr("y") || 0;
    const anchor = text.attr("text-anchor") || "start";
    let word;
    let line = [];
    let lineIndex = 0;
    text.text(null);
    let tspan = text
      .append("tspan")
      .attr("x", x)
      .attr("y", y)
      .attr("text-anchor", anchor);
    while ((word = words.pop())) {
      line.push(word);
      tspan.text(line.join(" "));
      if (tspan.node().getComputedTextLength() > width && line.length > 1) {
        line.pop();
        tspan.text(line.join(" "));
        line = [word];
        lineIndex += 1;
        tspan = text
          .append("tspan")
          .attr("x", x)
          .attr("y", y)
          .attr("dy", `${lineIndex * lineHeight}em`)
          .attr("text-anchor", anchor)
          .text(word);
      }
    }
  });
}

function drawArchitecture() {
  const description =
    `One CSR graph feeds the scalar reference and OpenMP and Vector-Sparse candidates. ${data.correctnessGate.bfs} ${data.correctnessGate.pagerankDelta} Only passing configurations proceed to timing and Layer 3 routing.`;
  setVisualText(
    "How the execution layers fit together",
    "A shared CSR input feeds the reference and candidate kernels; a correctness gate controls what can be measured.",
    "Only candidates that pass the correctness gate are timed and considered by the adaptive router.",
  );
  clearChart(description);
  const stages = data.layers;
  const x = d3.scaleBand().domain(stages.map((stage) => stage.id)).range([18, 622]).padding(0.13);
  const cardWidth = x.bandwidth();
  const cardY = 76;
  const cardHeight = 176;
  const descriptions = [
    "Scalar CSR reference",
    "OpenMP: push, pull, hybrid",
    "Vector-Sparse + AVX2 SIMD",
    "Spec / measured / v3 policy",
  ];

  const defs = svg.append("defs");
  defs
    .append("marker")
    .attr("id", "flow-arrow")
    .attr("viewBox", "0 0 10 10")
    .attr("refX", 8)
    .attr("refY", 5)
    .attr("markerWidth", 6)
    .attr("markerHeight", 6)
    .attr("orient", "auto-start-reverse")
    .append("path")
    .attr("d", "M 0 0 L 10 5 L 0 10 z")
    .attr("fill", chartColors.baseline);

  stages.slice(0, -1).forEach((stage, index) => {
    const next = stages[index + 1];
    svg
      .append("path")
      .attr("d", `M${x(stage.id) + cardWidth + 2},164 H${x(next.id) - 6}`)
      .attr("stroke", chartColors.baseline)
      .attr("stroke-width", 1.5)
      .attr("marker-end", "url(#flow-arrow)");
  });

  const cards = svg
    .selectAll(".architecture-card")
    .data(stages)
    .join("g")
    .attr("class", "architecture-card")
    .attr("transform", (stage) => `translate(${x(stage.id)},${cardY})`);

  cards
    .append("rect")
    .attr("width", cardWidth)
    .attr("height", cardHeight)
    .attr("rx", 11)
    .attr("fill", chartColors.surface)
    .attr("stroke", chartColors.line);

  cards
    .append("path")
    .attr("d", (_, index) =>
      d3
        .symbol()
        .type(
          [
            d3.symbolCircle,
            d3.symbolSquare,
            d3.symbolDiamond,
            d3.symbolTriangle,
          ][index],
        )
        .size(90)(),
    )
    .attr("transform", "translate(20,22)")
    .attr("fill", (_, index) =>
      [
        chartColors.baseline,
        chartColors.layer1,
        chartColors.layer2,
        chartColors.router,
      ][index],
    );

  cards
    .append("text")
    .attr("class", "chart-title")
    .attr("x", 12)
    .attr("y", 52)
    .text((stage) => stage.label);

  cards
    .append("text")
    .attr("class", "chart-label")
    .attr("x", 12)
    .attr("y", 78)
    .text((stage) => stage.detail)
    .call(wrapText, cardWidth - 24, 1.2);

  cards
    .append("text")
    .attr("class", "chart-label")
    .attr("x", 12)
    .attr("y", 132)
    .text((_, index) => descriptions[index])
    .call(wrapText, cardWidth - 24, 1.2);

  svg
    .append("text")
    .attr("class", "chart-title")
    .attr("x", 320)
    .attr("y", 278)
    .attr("text-anchor", "middle")
    .text("Correctness gate · before timing");
  svg
    .append("text")
    .attr("class", "chart-annotation")
    .attr("x", 320)
    .attr("y", 298)
    .attr("text-anchor", "middle")
    .text(data.correctnessGate.bfs);
  svg
    .append("text")
    .attr("class", "chart-annotation")
    .attr("x", 320)
    .attr("y", 314)
    .attr("text-anchor", "middle")
    .text(data.correctnessGate.pagerankDelta);
  svg
    .append("text")
    .attr("class", "chart-annotation")
    .attr("x", 320)
    .attr("y", 334)
    .attr("text-anchor", "middle")
    .text("Only passing configurations are measured and routed.");
  setChartSummary(description);
}

function drawLayout() {
  const layout = data.vectorSparse;
  const dense = currentLayout === "dense";
  const groupDescription = dense ? layout.denseGrouping : layout.sparseGrouping;
  const groupBy = dense ? "destination" : "source";
  const description = `A ${layout.totalBits}-bit Vector-Sparse element. ${layout.neighborBits} low bits store the ${layout.neighborDescription.toLowerCase()}; ${layout.metadataBits} high bits store ${layout.metadataDescription.toLowerCase()}. ${groupDescription}. The teaching edge records animate into groups by ${groupBy}.`;
  setVisualText(
    "Pack for the direction of travel",
    `${layout.totalBits}-bit elements combine a neighbour ID with flags and metadata.`,
    `${groupDescription}. Edge records regroup before vector execution.`,
  );
  clearChart(description);

  const startX = 46;
  const startY = 115;
  const totalWidth = 548;
  const barHeight = 70;
  const lowWidth = totalWidth * (layout.neighborBits / layout.totalBits);
  const highWidth = totalWidth * (layout.metadataBits / layout.totalBits);
  const highStart = startX + lowWidth;

  svg
    .append("text")
    .attr("class", "chart-title")
    .attr("x", startX)
    .attr("y", 77)
    .text(`${layout.totalBits}-bit Vector-Sparse element`);

  svg
    .append("rect")
    .attr("x", startX)
    .attr("y", startY)
    .attr("width", lowWidth)
    .attr("height", barHeight)
    .attr("rx", 7)
    .attr("fill", chartColors.layer1)
    .attr("stroke", chartColors.ink2)
    .attr("stroke-width", 1.5);
  svg
    .append("rect")
    .attr("x", highStart)
    .attr("y", startY)
    .attr("width", highWidth)
    .attr("height", barHeight)
    .attr("rx", 7)
    .attr("fill", chartColors.layer2)
    .attr("stroke", chartColors.ink2)
    .attr("stroke-width", 1.5)
    .attr("stroke-dasharray", "5 3");

  [startX + lowWidth / 2, highStart + highWidth / 2].forEach((centerX) => {
    svg
      .append("rect")
      .attr("x", centerX - 38)
      .attr("y", startY + 9)
      .attr("width", 76)
      .attr("height", 26)
      .attr("rx", 4)
      .attr("fill", chartColors.surface)
      .attr("stroke", chartColors.line);
  });

  svg
    .append("text")
    .attr("x", startX + lowWidth / 2)
    .attr("y", startY + 28)
    .attr("text-anchor", "middle")
    .attr("fill", chartColors.ink)
    .attr("font-weight", 700)
    .text(`${layout.neighborBits} bits`);
  svg
    .append("text")
    .attr("x", highStart + highWidth / 2)
    .attr("y", startY + 28)
    .attr("text-anchor", "middle")
    .attr("fill", chartColors.ink)
    .attr("font-weight", 700)
    .text(`${layout.metadataBits} bits`);

  svg
    .append("text")
    .attr("class", "chart-label")
    .attr("x", startX + lowWidth / 2)
    .attr("y", startY + barHeight + 25)
    .attr("text-anchor", "middle")
    .text(`${layout.neighborDescription} [${layout.neighborBits - 1}:0]`);
  svg
    .append("text")
    .attr("class", "chart-label")
    .attr("x", highStart + highWidth / 2)
    .attr("y", startY + barHeight + 25)
    .attr("text-anchor", "middle")
    .text(`${layout.metadataDescription} [${layout.totalBits - 1}:${layout.neighborBits}]`);

  const inputEdges = [
    { source: "B", destination: "D" },
    { source: "A", destination: "C" },
    { source: "D", destination: "C" },
    { source: "A", destination: "B" },
    { source: "C", destination: "D" },
    { source: "B", destination: "A" },
  ].map((edge) => ({ ...edge, id: `${edge.source}-${edge.destination}` }));
  const sortedEdges = [...inputEdges].sort((a, b) =>
    a[groupBy].localeCompare(b[groupBy]) ||
    a.source.localeCompare(b.source) ||
    a.destination.localeCompare(b.destination),
  );
  const chipWidth = 76;
  const chipGap = 12;
  const chipStartX = 34;
  const chipY = 266;
  const targetPositions = new Map(
    sortedEdges.map((edge, index) => [
      edge.id,
      chipStartX + index * (chipWidth + chipGap),
    ]),
  );

  svg
    .append("text")
    .attr("class", "chart-annotation")
    .attr("x", 320)
    .attr("y", 236)
    .attr("text-anchor", "middle")
    .text(`Teaching edges move into groups by ${groupBy}`);

  const groups = [];
  sortedEdges.forEach((edge, index) => {
    const key = edge[groupBy];
    const previous = groups.at(-1);
    if (previous?.key === key) {
      previous.lastIndex = index;
    } else {
      groups.push({ key, firstIndex: index, lastIndex: index });
    }
  });
  svg
    .append("g")
    .selectAll(".layout-group-label")
    .data(groups)
    .join("text")
    .attr("class", "layout-group-label chart-label")
    .attr("x", (group) => {
      const first = chipStartX + group.firstIndex * (chipWidth + chipGap);
      const last = chipStartX + group.lastIndex * (chipWidth + chipGap);
      return (first + last + chipWidth) / 2;
    })
    .attr("y", 257)
    .attr("text-anchor", "middle")
    .text((group) => `${groupBy} ${group.key}`);

  const chips = svg
    .append("g")
    .selectAll(".layout-edge-chip")
    .data(inputEdges, (edge) => edge.id)
    .join("g")
    .attr("class", "layout-edge-chip")
    .attr("transform", (_, index) =>
      `translate(${chipStartX + index * (chipWidth + chipGap)},${chipY})`,
    );
  chips
    .append("rect")
    .attr("width", chipWidth)
    .attr("height", 36)
    .attr("rx", 8)
    .attr("fill", chartColors.surface)
    .attr("stroke", dense ? chartColors.layer2 : chartColors.layer1)
    .attr("stroke-width", 2);
  chips
    .append("text")
    .attr("class", "chart-title")
    .attr("x", chipWidth / 2)
    .attr("y", 23)
    .attr("text-anchor", "middle")
    .text((edge) => `${edge.source} → ${edge.destination}`);

  const chipTargets = chips.transition().duration(
    window.matchMedia("(prefers-reduced-motion: reduce)").matches ? 0 : 650,
  );
  chipTargets
    .ease(d3.easeCubicInOut)
    .attr("transform", (edge) => `translate(${targetPositions.get(edge.id)},${chipY})`);

  setChartSummary(description);
}

function drawPerformance() {
  const graph = getGraph(currentGraph);
  const algorithm = data.algorithms.find((item) => item.id === currentAlgorithm);
  const records = data.performance
    .filter(
      (row) =>
        row.graph === currentGraph &&
        row.algorithm === currentAlgorithm,
    )
    .sort((a, b) => a.threads - b.threads);
  const description = records.length
    ? `${algorithm.label} on ${graph.label}. The line is best passing speedup by thread count. Whiskers show speedup derived from p25 to p75 timing.`
    : `No passing ${algorithm.label} records are available for ${graph.label}.`;
  setVisualText(
    `${algorithm.label} · ${graph.label}`,
    "Best passing median speedup; whiskers translate the timing quartiles to a speedup range.",
    "Baseline-relative speedup against thread count. The dashed line marks ideal scaling.",
  );
  clearChart(description);
  if (!records.length) {
    setChartSummary(description);
    return;
  }

  const margin = { top: 24, right: 24, bottom: 52, left: 58 };
  const width = SVG_WIDTH - margin.left - margin.right;
  const height = SVG_HEIGHT - margin.top - margin.bottom;
  const chart = svg
    .append("g")
    .attr("transform", `translate(${margin.left},${margin.top})`);
  const maxThreads = d3.max(records, (row) => row.threads);
  const maxSpeed = d3.max(records, (row) => Math.max(row.speedup, row.speedupP25 || 0));
  const yMax = Math.max(maxThreads, maxSpeed) * 1.12;
  const x = d3.scaleLinear().domain([0, maxThreads]).range([0, width]);
  const y = d3.scaleLinear().domain([0, yMax]).nice().range([height, 0]);

  chart
    .append("g")
    .attr("class", "chart-grid")
    .call(d3.axisLeft(y).ticks(5).tickSize(-width).tickFormat(""));
  chart
    .append("g")
    .attr("class", "chart-axis")
    .attr("transform", `translate(0,${height})`)
    .call(d3.axisBottom(x).tickValues(records.map((row) => row.threads)).tickFormat((p) => `p=${p}`));
  chart.append("g").attr("class", "chart-axis").call(d3.axisLeft(y).ticks(5));

  const ideal = [
    { threads: 0, speedup: 0 },
    { threads: maxThreads, speedup: maxThreads },
  ];
  chart
    .append("path")
    .datum(ideal)
    .attr("fill", "none")
    .attr("stroke", chartColors.ink2)
    .attr("opacity", 0.4)
    .attr("stroke-dasharray", "5 5")
    .attr("d", d3.line().x((row) => x(row.threads)).y((row) => y(row.speedup)));

  chart
    .append("path")
    .datum(records)
    .attr("fill", "none")
    .attr("stroke", chartColors.ink2)
    .attr("opacity", 0.65)
    .attr("stroke-width", 3)
    .attr("d", d3.line().x((row) => x(row.threads)).y((row) => y(row.speedup)));

  const points = chart
    .selectAll(".performance-point")
    .data(records)
    .join("g")
    .attr("class", "performance-point")
    .attr("transform", (row) => `translate(${x(row.threads)},${y(row.speedup)})`);

  points
    .filter((row) => row.speedupP25 != null && row.speedupP75 != null)
    .append("line")
    .attr("y1", (row) => y(row.speedupP25) - y(row.speedup))
    .attr("y2", (row) => y(row.speedupP75) - y(row.speedup))
    .attr("stroke", (row) => layerColor(row.layer))
    .attr("stroke-width", 2);

  points
    .filter((row) => row.speedupP25 != null && row.speedupP75 != null)
    .append("path")
    .attr("d", (row) => {
      const delta = Math.abs(y(row.speedupP25) - y(row.speedupP75)) / 2;
      return `M-5,${-delta} H5 M-5,${delta} H5`;
    })
    .attr("transform", "rotate(0)")
    .attr("stroke", (row) => layerColor(row.layer))
    .attr("stroke-width", 2);

  points
    .append("path")
    .attr("d", (row) =>
      d3
        .symbol()
        .type(row.layer === "L1" ? d3.symbolCircle : d3.symbolSquare)
        .size(105)(),
    )
    .attr("fill", (row) => layerColor(row.layer))
    .attr("stroke", chartColors.surface)
    .attr("stroke-width", 2);

  points
    .append("title")
    .text(
      (row) =>
        `p=${row.threads}; ${row.layer}; speedup ${formatNumber(row.speedup)}x; efficiency ${formatNumber(row.efficiency)}; median ${formatNumber(row.medianMs)} ms`,
    );

  chart
    .append("text")
    .attr("class", "chart-label")
    .attr("x", width / 2)
    .attr("y", height + 40)
    .attr("text-anchor", "middle")
    .text("threads");
  chart
    .append("text")
    .attr("class", "chart-label")
    .attr("transform", "rotate(-90)")
    .attr("x", -height / 2)
    .attr("y", -43)
    .attr("text-anchor", "middle")
    .text("speedup");

  const superlinearRows = records.filter(
    (row) => row.speedup > row.threads && row.selfSpeedup != null,
  );
  const annotated = superlinearRows.at(-1);
  if (annotated) {
    chart
      .append("text")
      .attr("class", "chart-annotation")
      .attr("x", width)
      .attr("y", 12)
      .attr("text-anchor", "end")
      .text(
        `p=${annotated.threads}: self-relative ${formatNumber(annotated.selfSpeedup)}x`,
      );
  }

  const legend = svg.append("g").attr("transform", `translate(${margin.left + 8},${SVG_HEIGHT - 8})`);
  legend
    .append("line")
    .attr("x1", 0)
    .attr("x2", 20)
    .attr("y1", -2)
    .attr("y2", -2)
    .attr("stroke", chartColors.ink2)
    .attr("opacity", 0.4)
    .attr("stroke-dasharray", "5 5");
  legend.append("text").attr("class", "chart-legend").attr("x", 26).text("ideal");
  legend
    .append("path")
    .attr("d", d3.symbol().type(d3.symbolCircle).size(55)())
    .attr("transform", "translate(88,-2)")
    .attr("fill", chartColors.layer1);
  legend
    .append("text")
    .attr("class", "chart-legend")
    .attr("x", 98)
    .text(data.layers.find((layer) => layer.id === "L1").label);
  legend
    .append("path")
    .attr("d", d3.symbol().type(d3.symbolSquare).size(55)())
    .attr("transform", "translate(166,-2)")
    .attr("fill", chartColors.layer2);
  legend
    .append("text")
    .attr("class", "chart-legend")
    .attr("x", 176)
    .text(data.layers.find((layer) => layer.id === "L2").label);

  const selfNote = superlinearRows
    .map(
      (row) =>
        `At p=${row.threads}, baseline-relative speedup ${formatNumber(row.speedup)}x exceeds the thread count; self-relative speedup in ${row.layer} is ${formatNumber(row.selfSpeedup)}x.`,
    )
    .join(" ");
  if (superlinearRows.length) {
    $("#visual-caption").textContent =
      "Baseline-relative speedup; whiskers show the interquartile timing range. " +
      "The hybrid BFS can do less work than the direction-static sequential baseline. " +
      selfNote;
  }
  const summary = records
    .map(
      (row) =>
        `${threadLabel(row.threads)}: speedup ${formatNumber(row.speedup)}x, efficiency ${formatNumber(row.efficiency)}, selected ${row.layer}, ${row.trials} timed trials.`,
    )
    .join(" ");
  setChartSummary(`${description} ${summary} ${selfNote}`);
}

function drawRouter() {
  const graph = getGraph(currentGraph);
  const algorithm = data.algorithms.find((item) => item.id === currentAlgorithm);
  const threads = Number(routerThreads.value);
  const records = data.routerRegrets.filter(
    (row) =>
      row.dataset === currentDataset &&
      row.graph === currentGraph &&
      row.algorithm === currentAlgorithm &&
      row.threads === threads,
  );
  const description = records.length
    ? `${algorithm.label} router regret for ${graph.label} at p=${threads}. Lower bars are closer to the best measured configuration.`
    : `No router comparison is recorded for ${algorithm.label} on ${graph.label} at the selected thread count.`;
  setVisualText(
    `${currentDataset === "held-out" ? "Held-out" : "In-sample"} router regret`,
    `${algorithm.label} on ${graph.label}; compare the three routing rules.`,
    "Regret is router time divided by the best-configuration time. Lower is better.",
  );
  clearChart(description);
  if (!records.length) {
    setChartSummary(description);
    return;
  }

  const margin = { top: 28, right: 20, bottom: 58, left: 54 };
  const width = SVG_WIDTH - margin.left - margin.right;
  const height = SVG_HEIGHT - margin.top - margin.bottom;
  const chart = svg
    .append("g")
    .attr("transform", `translate(${margin.left},${margin.top})`);
  const routers = records.map((row) => row.router);
  const x = d3.scaleBand().domain(routers).range([0, width]).padding(0.3);
  const lower = d3.min(data.routerRegrets, (row) => row.regret);
  const upper = d3.max(records, (row) => row.regret) * 1.18;
  const y = d3.scaleLinear().domain([lower, upper]).nice().range([height, 0]);

  chart
    .append("g")
    .attr("class", "chart-grid")
    .call(d3.axisLeft(y).ticks(5).tickSize(-width).tickFormat(""));
  chart
    .append("g")
    .attr("class", "chart-axis")
    .attr("transform", `translate(0,${height})`)
    .call(d3.axisBottom(x));
  chart.append("g").attr("class", "chart-axis").call(d3.axisLeft(y).ticks(5));

  chart
    .append("line")
    .attr("x1", 0)
    .attr("x2", width)
    .attr("y1", y(lower))
    .attr("y2", y(lower))
    .attr("stroke", chartColors.ink2)
    .attr("opacity", 0.4)
    .attr("stroke-dasharray", "4 4");

  const maxRegret = d3.max(records, (row) => row.regret);
  chart
    .selectAll(".regret-bar")
    .data(records)
    .join("rect")
    .attr("class", "regret-bar")
    .attr("x", (row) => x(row.router))
    .attr("y", (row) => y(row.regret))
    .attr("width", x.bandwidth())
    .attr("height", (row) => Math.max(0, y(lower) - y(row.regret)))
    .attr("rx", 5)
    .attr("fill", (row) =>
      row.regret === maxRegret && maxRegret > lower
        ? chartColors.bad
        : routerColor(row.router),
    )
    .attr("stroke", chartColors.ink2)
    .attr("stroke-width", 1.5)
    .attr("stroke-dasharray", (row) => {
      if (row.router.toLowerCase().includes("spec")) return "2 2";
      if (row.router.toLowerCase().includes("v3")) return "6 2";
      return null;
    });

  chart
    .selectAll(".regret-value")
    .data(records)
    .join("text")
    .attr("class", "chart-value")
    .attr("x", (row) => x(row.router) + x.bandwidth() / 2)
    .attr("y", (row) => y(row.regret) - 8)
    .attr("text-anchor", "middle")
    .text((row) => formatNumber(row.regret));

  chart
    .append("text")
    .attr("class", "chart-label")
    .attr("transform", "rotate(-90)")
    .attr("x", -height / 2)
    .attr("y", -40)
    .attr("text-anchor", "middle")
    .text("regret");

  setChartSummary(
    `${description} ${records
      .map((row) => `${row.router}: ${formatNumber(row.regret)} regret.`)
      .join(" ")}`,
  );
}

function drawWeakScaling() {
  const groups = d3.groups(
    data.weakScaling,
    (row) => `${row.algorithm}-${row.layer}`,
  );
  const description =
    "Weak scaling on R-MAT: each curve compares the smallest-graph minimum time with the minimum time at progressively larger graph scales.";
  setVisualText(
    "The graph grows with the worker count",
    "Each line is a layer and algorithm; lower relative time means more of the added work was absorbed.",
    "Weak-scaling ratios use the best passing minimum time per graph and layer.",
  );
  clearChart(description);

  const margin = { top: 24, right: 24, bottom: 70, left: 58 };
  const width = SVG_WIDTH - margin.left - margin.right;
  const height = SVG_HEIGHT - margin.top - margin.bottom;
  const chart = svg
    .append("g")
    .attr("transform", `translate(${margin.left},${margin.top})`);
  const threadCounts = [...new Set(data.weakScaling.map((row) => row.threads))].sort(
    (a, b) => a - b,
  );
  const x = d3.scaleLinear().domain([0, d3.max(threadCounts)]).range([0, width]);
  const y = d3
    .scaleLinear()
    .domain([0, d3.max(data.weakScaling, (row) => row.relativeTime) * 1.08])
    .nice()
    .range([height, 0]);
  const layerLabels = Object.fromEntries(
    data.layers.map((layer) => [layer.id, layer.label]),
  );
  const dashes = {
    "bfs-L1": null,
    "bfs-L2": "6 3",
    "prdelta-L1": "2 3",
    "prdelta-L2": "8 3 2 3",
  };

  chart
    .append("g")
    .attr("class", "chart-grid")
    .call(d3.axisLeft(y).ticks(5).tickSize(-width).tickFormat(""));
  chart
    .append("g")
    .attr("class", "chart-axis")
    .attr("transform", `translate(0,${height})`)
    .call(d3.axisBottom(x).tickValues(threadCounts).tickFormat((p) => `p=${p}`));
  chart.append("g").attr("class", "chart-axis").call(d3.axisLeft(y).ticks(5));

  groups.forEach(([key, rows], index) => {
    rows.sort((a, b) => a.threads - b.threads);
    const color = layerColor(rows[0].layer);
    chart
      .append("path")
      .datum(rows)
      .attr("fill", "none")
      .attr("stroke", color)
      .attr("stroke-width", 2.5)
      .attr("stroke-dasharray", dashes[key])
      .attr("d", d3.line().x((row) => x(row.threads)).y((row) => y(row.relativeTime)));
    chart
      .selectAll(`.weak-point-${index}`)
      .data(rows)
      .join("path")
      .attr("class", `weak-point-${index}`)
      .attr("d", d3.symbol().type(markerType(key)).size(70)())
      .attr("transform", (row) => `translate(${x(row.threads)},${y(row.relativeTime)})`)
      .attr("fill", color)
      .append("title")
      .text(
        (row) =>
          `${row.algorithmLabel}, ${layerLabels[row.layer]}, p=${row.threads}, ratio ${formatNumber(row.relativeTime)}x`,
      );
  });

  chart
    .append("text")
    .attr("class", "chart-label")
    .attr("transform", "rotate(-90)")
    .attr("x", -height / 2)
    .attr("y", -43)
    .attr("text-anchor", "middle")
    .text("relative time");
  chart
    .append("text")
    .attr("class", "chart-label")
    .attr("x", width / 2)
    .attr("y", height + 40)
    .attr("text-anchor", "middle")
    .text("threads");

  const legend = svg.append("g").attr("transform", `translate(${margin.left},${SVG_HEIGHT - 26})`);
  groups.forEach(([key, rows], index) => {
    const algorithm = data.algorithms.find((item) => item.id === rows[0].algorithm);
    const layerLabel = layerLabels[rows[0].layer];
    const xPosition = (index % 2) * 200;
    const yPosition = Math.floor(index / 2) * 14;
    legend
      .append("line")
      .attr("x1", xPosition)
      .attr("x2", xPosition + 16)
      .attr("y1", yPosition - 2)
      .attr("y2", yPosition - 2)
      .attr("stroke", layerColor(rows[0].layer))
      .attr("stroke-width", 2.5)
      .attr("stroke-dasharray", dashes[key]);
    legend
      .append("path")
      .attr("d", d3.symbol().type(markerType(key)).size(48)())
      .attr("transform", `translate(${xPosition + 8},${yPosition - 2})`)
      .attr("fill", layerColor(rows[0].layer));
    legend
      .append("text")
      .attr("class", "chart-legend")
      .attr("x", xPosition + 22)
      .attr("y", yPosition + 2)
      .text(`${algorithm.label} · ${layerLabel}`);
  });

  setChartSummary(
    `${description} ${data.weakScaling
      .map(
        (row) =>
          `${row.algorithmLabel}, ${layerLabels[row.layer]}, p=${row.threads}: ${formatNumber(row.relativeTime)}x.`,
      )
      .join(" ")}`,
  );
}

function drawBandwidth() {
  const records = data.machine.bandwidth;
  const description = `Measured memory bandwidth on a ${data.machine.numaNodes}-node UMA system. Bandwidth rises at low thread counts, then flattens.`;
  setVisualText(
    "Memory bandwidth reaches a plateau",
    `STREAM measurements on ${data.machine.cpu}; the system reports ${data.machine.numaNodes} NUMA node.`,
    "Bandwidth values are read from the hardware report.",
  );
  clearChart(description);

  const margin = { top: 28, right: 24, bottom: 52, left: 58 };
  const width = SVG_WIDTH - margin.left - margin.right;
  const height = SVG_HEIGHT - margin.top - margin.bottom;
  const chart = svg
    .append("g")
    .attr("transform", `translate(${margin.left},${margin.top})`);
  const x = d3
    .scaleBand()
    .domain(records.map((row) => row.threads))
    .range([0, width])
    .padding(0.28);
  const y = d3
    .scaleLinear()
    .domain([0, d3.max(records, (row) => row.gigabytesPerSecond) * 1.15])
    .nice()
    .range([height, 0]);

  chart
    .append("g")
    .attr("class", "chart-grid")
    .call(d3.axisLeft(y).ticks(5).tickSize(-width).tickFormat(""));
  chart
    .append("g")
    .attr("class", "chart-axis")
    .attr("transform", `translate(0,${height})`)
    .call(d3.axisBottom(x).tickFormat((threads) => `p=${threads}`));
  chart.append("g").attr("class", "chart-axis").call(d3.axisLeft(y).ticks(5));

  chart
    .selectAll(".bandwidth-bar")
    .data(records)
    .join("rect")
    .attr("class", "bandwidth-bar")
    .attr("x", (row) => x(row.threads))
    .attr("y", (row) => y(row.gigabytesPerSecond))
    .attr("width", x.bandwidth())
    .attr("height", (row) => height - y(row.gigabytesPerSecond))
    .attr("rx", 5)
    .attr("fill", chartColors.layer1);

  chart
    .selectAll(".bandwidth-value")
    .data(records)
    .join("text")
    .attr("class", "chart-value")
    .attr("x", (row) => x(row.threads) + x.bandwidth() / 2)
    .attr("y", (row) => y(row.gigabytesPerSecond) - 8)
    .attr("text-anchor", "middle")
    .text((row) => formatNumber(row.gigabytesPerSecond, 1));

  chart
    .append("text")
    .attr("class", "chart-label")
    .attr("transform", "rotate(-90)")
    .attr("x", -height / 2)
    .attr("y", -42)
    .attr("text-anchor", "middle")
    .text("GB/s");

  setChartSummary(
    `${description} ${records
      .map((row) => `${threadLabel(row.threads)}: ${formatNumber(row.gigabytesPerSecond, 1)} GB/s.`)
      .join(" ")}`,
  );
}

function drawFrontier() {
  const graph = d3.select("#frontier-visual");
  const title = "Breadth-first search frontier simulation";
  const frontierLabel = [...frontierNodes].join(", ");
  const description = frontierNodes.size
    ? `${frontierMode === "push" ? "SparsePush" : "DensePull"} mode. Current frontier: ${frontierLabel}.`
    : "Traversal complete. Every node in this teaching graph has been visited.";
  graph
    .attr("aria-label", description)
    .select("#frontier-svg-title")
    .text(title);
  graph.select("#frontier-svg-description").text(description);
  graph.selectAll("g.simulation-drawing").remove();

  const drawing = graph.append("g").attr("class", "simulation-drawing");
  const nodeById = new Map(frontierGraph.nodes.map((node) => [node.id, node]));
  const colors = chartColors;
  const marker = drawing
    .append("defs")
    .append("marker")
    .attr("id", "frontier-arrow")
    .attr("viewBox", "0 -5 10 10")
    .attr("refX", 8)
    .attr("refY", 0)
    .attr("markerWidth", 6)
    .attr("markerHeight", 6)
    .attr("orient", "auto");
  marker
    .append("path")
    .attr("d", "M0,-5L10,0L0,5")
    .attr("fill", colors.line);

  drawing
    .append("g")
    .attr("aria-hidden", "true")
    .selectAll("line")
    .data(frontierGraph.edges)
    .join("line")
    .attr("class", (edge, index) =>
      `sim-edge${activeFrontierEdges.has(index) ? " is-active" : ""}${frontierMode === "pull" && activeFrontierEdges.has(index) ? " is-pull" : ""}`,
    )
    .attr("x1", ([sourceId, targetId]) => {
      const source = nodeById.get(sourceId);
      const target = nodeById.get(targetId);
      const angle = Math.atan2(target.y - source.y, target.x - source.x);
      return source.x + Math.cos(angle) * 25;
    })
    .attr("y1", ([sourceId, targetId]) => {
      const source = nodeById.get(sourceId);
      const target = nodeById.get(targetId);
      const angle = Math.atan2(target.y - source.y, target.x - source.x);
      return source.y + Math.sin(angle) * 25;
    })
    .attr("x2", ([sourceId, targetId]) => {
      const source = nodeById.get(sourceId);
      const target = nodeById.get(targetId);
      const angle = Math.atan2(target.y - source.y, target.x - source.x);
      return target.x - Math.cos(angle) * 27;
    })
    .attr("y2", ([sourceId, targetId]) => {
      const source = nodeById.get(sourceId);
      const target = nodeById.get(targetId);
      const angle = Math.atan2(target.y - source.y, target.x - source.x);
      return target.y - Math.sin(angle) * 27;
    })
    .attr("marker-end", "url(#frontier-arrow)");

  const symbols = {
    frontier: d3.symbolDiamond,
    visited: d3.symbolSquare,
    unseen: d3.symbolCircle,
  };
  drawing
    .append("g")
    .selectAll("g")
    .data(frontierGraph.nodes)
    .join("g")
    .attr("class", (node) => {
      const state = frontierNodes.has(node.id)
        ? "frontier"
        : visitedNodes.has(node.id)
          ? "visited"
          : "unseen";
      return `sim-node is-${state}`;
    })
    .attr("transform", (node) => `translate(${node.x},${node.y})`)
    .attr("aria-label", (node) => {
      const state = frontierNodes.has(node.id)
        ? "frontier"
        : visitedNodes.has(node.id)
          ? "visited"
          : "unseen";
      return `Node ${node.id}, ${state}`;
    })
    .call((nodes) => {
      nodes
        .append("path")
        .attr("class", "sim-node-shape")
        .attr("d", (node) => {
          const state = frontierNodes.has(node.id)
            ? "frontier"
            : visitedNodes.has(node.id)
              ? "visited"
              : "unseen";
          return d3.symbol()
            .type(symbols[state])
            .size(state === "frontier" ? 1500 : 1250)();
        })
        .attr("fill", (node) => {
          if (frontierNodes.has(node.id)) return colors.layer2;
          if (visitedNodes.has(node.id)) return colors.layer1;
          return colors.surface;
        })
        .attr("stroke", (node) => {
          if (frontierNodes.has(node.id)) return colors.layer2;
          if (visitedNodes.has(node.id)) return colors.layer1;
          return colors.ink2;
        });
      nodes
        .append("text")
        .attr("class", "sim-node-label")
        .text((node) => node.id);
    });

  $("#frontier-stage-label").textContent = frontierNodes.size
    ? visitedNodes.size
      ? "Frontier advanced"
      : "Source ready"
    : "Traversal complete";
  $("#frontier-status").textContent = frontierNodes.size
    ? `Frontier: ${frontierLabel}. Ready to expand.`
    : "All reachable nodes visited. Traversal complete.";
  $("#frontier-step").disabled = frontierNodes.size === 0;
  $("#frontier-play").disabled = frontierNodes.size === 0;
  $("#frontier-explanation").textContent = frontierMode === "push"
    ? "SparsePush follows edges out from the current frontier and claims newly reached nodes."
    : "DensePull scans unseen nodes and checks whether any incoming neighbour is in the current frontier.";
}

function advanceFrontier() {
  if (!frontierNodes.size) return false;

  const nextFrontier = new Set();
  const activeEdges = new Set();
  if (frontierMode === "push") {
    frontierGraph.edges.forEach(([source, target], index) => {
      if (!frontierNodes.has(source)) return;
      activeEdges.add(index);
      if (!visitedNodes.has(target) && !frontierNodes.has(target)) {
        nextFrontier.add(target);
      }
    });
  } else {
    frontierGraph.nodes.forEach(({ id: target }) => {
      if (visitedNodes.has(target) || frontierNodes.has(target)) return;
      const incomingEdge = frontierGraph.edges.findIndex(
        ([source, destination]) => destination === target && frontierNodes.has(source),
      );
      if (incomingEdge !== -1) {
        activeEdges.add(incomingEdge);
        nextFrontier.add(target);
      }
    });
  }

  frontierNodes.forEach((node) => visitedNodes.add(node));
  frontierNodes = nextFrontier;
  activeFrontierEdges = activeEdges;
  drawFrontier();
  return frontierNodes.size > 0;
}

function stopFrontierPlayback() {
  if (frontierTimer !== null) {
    window.clearInterval(frontierTimer);
    frontierTimer = null;
  }
  $("#frontier-play").textContent = "Play traversal";
  $("#frontier-play").setAttribute("aria-label", "Play BFS traversal");
}

function setupFrontierSimulation() {
  document.querySelectorAll("[data-bfs-mode]").forEach((button) => {
    button.addEventListener("click", () => {
      frontierMode = button.dataset.bfsMode;
      activeFrontierEdges = new Set();
      document.querySelectorAll("[data-bfs-mode]").forEach((modeButton) => {
        modeButton.setAttribute("aria-pressed", String(modeButton === button));
      });
      drawFrontier();
    });
  });

  $("#frontier-step").addEventListener("click", () => {
    advanceFrontier();
  });
  $("#frontier-play").addEventListener("click", () => {
    if (frontierTimer !== null) {
      stopFrontierPlayback();
      return;
    }
    $("#frontier-play").textContent = "Pause traversal";
    $("#frontier-play").setAttribute("aria-label", "Pause BFS traversal");
    frontierTimer = window.setInterval(() => {
      if (!advanceFrontier()) stopFrontierPlayback();
    }, 1100);
  });
  $("#frontier-reset").addEventListener("click", () => {
    stopFrontierPlayback();
    frontierNodes = new Set(["A"]);
    visitedNodes = new Set();
    activeFrontierEdges = new Set();
    drawFrontier();
  });
  drawFrontier();
}

function resetPageRankState() {
  const initialValue = 1 / pagerankGraph.nodes.length;
  pagerankState = {
    rank: pagerankGraph.nodes.map(() => initialValue),
    delta: pagerankGraph.nodes.map(() => initialValue),
    active: new Set(pagerankGraph.nodes.map((node) => node.id)),
    iteration: 0,
    edgeContributions: [],
  };
}

function drawPageRank(animate = false) {
  const graph = d3.select("#pagerank-visual");
  const activeNames = pagerankGraph.nodes
    .filter((node) => pagerankState.active.has(node.id))
    .map((node) => node.id);
  const description = pagerankState.iteration === 0
    ? "Initial state: every node is active with a uniform delta."
    : activeNames.length
      ? `Current active nodes: ${activeNames.join(", ")}. Active edges show delta contributions.`
      : "No active nodes remain above the activation threshold.";

  graph
    .attr("aria-label", description)
    .select("#pagerank-svg-title")
    .text("PageRankDelta update simulation");
  graph.select("#pagerank-svg-description").text(description);
  graph.selectAll("g.pagerank-drawing").remove();

  const drawing = graph.append("g").attr("class", "pagerank-drawing");
  const colors = chartColors;
  const nodeById = new Map(pagerankGraph.nodes.map((node) => [node.id, node]));
  const contributionByEdge = new Map(
    pagerankState.edgeContributions.map(({ index, value }) => [index, value]),
  );
  const maxContribution = d3.max(
    [...contributionByEdge.values()],
    (value) => Math.abs(value),
  ) || 1;
  const markerColors = {
    neutral: colors.line,
    positive: colors.layer2,
    negative: colors.layer1,
  };
  const defs = drawing.append("defs");
  Object.entries(markerColors).forEach(([name, color]) => {
    defs
      .append("marker")
      .attr("id", `pagerank-arrow-${name}`)
      .attr("viewBox", "0 -5 10 10")
      .attr("refX", 8)
      .attr("refY", 0)
      .attr("markerWidth", 6)
      .attr("markerHeight", 6)
      .attr("orient", "auto")
      .append("path")
      .attr("d", "M0,-5L10,0L0,5")
      .attr("fill", color);
  });

  const edgeItems = pagerankGraph.edges.map(([sourceId, targetId], index) => {
    const source = nodeById.get(sourceId);
    const target = nodeById.get(targetId);
    const angle = Math.atan2(target.y - source.y, target.x - source.x);
    const contribution = contributionByEdge.get(index);
    const sign = contribution === undefined
      ? "neutral"
      : contribution < 0
        ? "negative"
        : "positive";
    return {
      sourceId,
      targetId,
      index,
      contribution,
      sign,
      x1: source.x + Math.cos(angle) * 25,
      y1: source.y + Math.sin(angle) * 25,
      x2: target.x - Math.cos(angle) * 27,
      y2: target.y - Math.sin(angle) * 27,
    };
  });

  drawing
    .append("g")
    .attr("aria-hidden", "true")
    .selectAll("line")
    .data(edgeItems)
    .join("line")
    .attr("class", (edge) =>
      edge.sign === "neutral" ? "pr-edge" : `pr-edge is-${edge.sign}`,
    )
    .attr("x1", (edge) => edge.x1)
    .attr("y1", (edge) => edge.y1)
    .attr("x2", (edge) => edge.x2)
    .attr("y2", (edge) => edge.y2)
    .attr("stroke-width", (edge) =>
      edge.contribution === undefined
        ? 2
        : 2 + 3 * Math.abs(edge.contribution) / maxContribution,
    )
    .attr("marker-end", (edge) => `url(#pagerank-arrow-${edge.sign})`);

  if (animate && pagerankState.edgeContributions.length &&
      !window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
    drawing
      .append("g")
      .attr("aria-hidden", "true")
      .selectAll("circle")
      .data(edgeItems.filter((edge) => edge.contribution !== undefined))
      .join("circle")
      .attr("class", "pr-pulse")
      .attr("cx", (edge) => edge.x1)
      .attr("cy", (edge) => edge.y1)
      .attr("r", 5)
      .attr("fill", (edge) => markerColors[edge.sign])
      .transition()
      .duration(750)
      .ease(d3.easeLinear)
      .attr("cx", (edge) => edge.x2)
      .attr("cy", (edge) => edge.y2)
      .style("opacity", 0.1)
      .remove();
  }

  const maxDelta = d3.max(pagerankState.delta, Math.abs) || 1;
  const symbols = {
    positive: d3.symbolCircle,
    negative: d3.symbolDiamond,
    inactive: d3.symbolSquare,
  };
  const nodeItems = pagerankGraph.nodes.map((node, index) => {
    const delta = pagerankState.delta[index];
    const isActive = pagerankState.active.has(node.id);
    return {
      ...node,
      delta,
      state: !isActive ? "inactive" : delta < 0 ? "negative" : "positive",
    };
  });

  const nodeGroups = drawing
    .append("g")
    .selectAll("g")
    .data(nodeItems)
    .join("g")
    .attr("class", (node) => `pr-node is-${node.state}`)
    .attr("transform", (node) => `translate(${node.x},${node.y})`)
    .attr("aria-label", (node) =>
      node.state === "inactive"
        ? `Node ${node.id}, inactive`
        : `Node ${node.id}, active with ${node.state} delta`,
    );
  nodeGroups
    .append("path")
    .attr("class", "pr-node-shape")
    .attr("d", (node) =>
      d3
        .symbol()
        .type(symbols[node.state])
        .size(1050 + 850 * Math.abs(node.delta) / maxDelta)(),
    )
    .attr("fill", (node) => {
      if (node.state === "positive") return colors.layer2;
      if (node.state === "negative") return colors.layer1;
      return colors.surface;
    })
    .attr("stroke", (node) => {
      if (node.state === "positive") return colors.layer2;
      if (node.state === "negative") return colors.layer1;
      return colors.ink2;
    });
  nodeGroups
    .append("text")
    .attr("class", "pr-node-label")
    .text((node) => node.id);
  nodeGroups
    .filter((node) => node.state !== "inactive")
    .append("text")
    .attr("class", "pr-node-sign")
    .attr("x", 19)
    .attr("y", -17)
    .text((node) => node.delta < 0 ? "-" : "+");

  $("#pagerank-stage-label").textContent = pagerankState.iteration === 0
    ? "Uniform delta ready"
    : activeNames.length
      ? "Next active set ready"
      : "No active delta";
  $("#pagerank-status").textContent = pagerankState.iteration === 0
    ? "Every node starts active with a uniform delta. Advance to follow its contributions."
    : activeNames.length
      ? `Active next: ${activeNames.join(", ")}. Pulses show the contributions used for this update.`
      : "No vertices remain above the activation threshold; the delta frontier is empty.";
  $("#pagerank-explanation").textContent = pagerankState.iteration === 0
    ? "The first pass gathers contributions from all vertices, then applies the initial rank update."
    : "Each active source sends delta/out-degree. Destinations sum incoming contributions, update rank, and test the next delta.";
  const finished = !activeNames.length ||
    pagerankState.iteration >= PAGERANK_MAX_ITERATIONS;
  $("#pagerank-step").disabled = finished;
  $("#pagerank-play").disabled = finished;
}

function advancePageRank() {
  if (!pagerankState || !pagerankState.active.size ||
      pagerankState.iteration >= PAGERANK_MAX_ITERATIONS) {
    return false;
  }

  const nodeIndex = new Map(pagerankGraph.nodes.map((node, index) => [node.id, index]));
  const outEdges = new Map(pagerankGraph.nodes.map((node) => [node.id, []]));
  pagerankGraph.edges.forEach(([source], index) => {
    outEdges.get(source).push(index);
  });
  const neighborSums = pagerankGraph.nodes.map(() => 0);
  const edgeContributions = [];
  pagerankState.active.forEach((sourceId) => {
    const sourceIndex = nodeIndex.get(sourceId);
    const sourceEdges = outEdges.get(sourceId);
    if (!sourceEdges.length) return;
    const contribution = pagerankState.delta[sourceIndex] / sourceEdges.length;
    sourceEdges.forEach((edgeIndex) => {
      const targetId = pagerankGraph.edges[edgeIndex][1];
      neighborSums[nodeIndex.get(targetId)] += contribution;
      edgeContributions.push({ index: edgeIndex, value: contribution });
    });
  });

  const firstUpdate = pagerankState.iteration === 0;
  const oneOverN = 1 / pagerankGraph.nodes.length;
  const rank = [...pagerankState.rank];
  const delta = [...pagerankState.delta];
  const active = new Set();
  pagerankGraph.nodes.forEach((node, index) => {
    if (firstUpdate) {
      rank[index] =
        PAGERANK_DAMPING * neighborSums[index] +
        (1 - PAGERANK_DAMPING) * oneOverN;
      delta[index] = rank[index] - oneOverN;
    } else {
      delta[index] = PAGERANK_DAMPING * neighborSums[index];
      rank[index] += delta[index];
    }
    if (Math.abs(delta[index]) > PAGERANK_EPSILON * rank[index]) {
      active.add(node.id);
    }
  });

  pagerankState = {
    rank,
    delta,
    active,
    iteration: pagerankState.iteration + 1,
    edgeContributions,
  };
  drawPageRank(true);
  return active.size > 0 &&
    pagerankState.iteration < PAGERANK_MAX_ITERATIONS;
}

function stopPageRankPlayback() {
  if (pagerankTimer !== null) {
    window.clearInterval(pagerankTimer);
    pagerankTimer = null;
  }
  $("#pagerank-play").textContent = "Play updates";
  $("#pagerank-play").setAttribute("aria-label", "Play PageRankDelta updates");
}

function setupPageRankLab() {
  resetPageRankState();
  $("#pagerank-step").addEventListener("click", advancePageRank);
  $("#pagerank-play").addEventListener("click", () => {
    if (pagerankTimer !== null) {
      stopPageRankPlayback();
      return;
    }
    $("#pagerank-play").textContent = "Pause updates";
    $("#pagerank-play").setAttribute("aria-label", "Pause PageRankDelta updates");
    pagerankTimer = window.setInterval(() => {
      if (!advancePageRank()) stopPageRankPlayback();
    }, 850);
  });
  $("#pagerank-reset").addEventListener("click", () => {
    stopPageRankPlayback();
    resetPageRankState();
    drawPageRank();
  });
  drawPageRank();
}

function configureControls() {
  const showBenchmarks = ["scaling", "router", "heldout"].includes(currentStep);
  benchmarkControls.hidden = !showBenchmarks;
  routerControls.hidden = !["router", "heldout"].includes(currentStep);
  layoutControls.hidden = currentStep !== "layout";

  if (currentStep === "heldout" && currentDataset !== "held-out") {
    currentDataset = "held-out";
    document.querySelectorAll("[data-dataset]").forEach((button) => {
      button.setAttribute(
        "aria-pressed",
        String(button.dataset.dataset === currentDataset),
      );
    });
  }

  const graphDataset =
    currentStep === "heldout" ||
    (currentStep === "router" && currentDataset === "held-out")
      ? "held-out"
      : "in-sample";
  const options = graphOptions(graphDataset);
  if (!options.some((option) => option.value === currentGraph)) {
    currentGraph = options[0]?.value || "";
  }
  setOptions(graphChoice, options, currentGraph);
}

function drawCurrentStep() {
  configureControls();
  if (currentStep === "layout") {
    drawLayout();
  } else if (currentStep === "scaling") {
    drawPerformance();
  } else if (currentStep === "router" || currentStep === "heldout") {
    drawRouter();
  } else if (currentStep === "weak") {
    drawWeakScaling();
  } else if (currentStep === "limits") {
    drawBandwidth();
  } else {
    drawArchitecture();
  }
}

function activateStep(stepElement) {
  document.querySelectorAll(".story-step").forEach((step) => {
    const active = step === stepElement;
    step.classList.toggle("is-active", active);
    step.setAttribute("aria-current", active ? "step" : "false");
  });
  currentStep = stepElement.dataset.step;
  drawCurrentStep();
}

function setupScrollytelling() {
  const steps = document.querySelectorAll(".story-step");
  if (!window.scrollama) {
    throw new Error("Scrollama did not load from its pinned CDN URL.");
  }
  const scroller = window.scrollama();
  scroller
    .setup({ step: ".story-step", offset: 0.58, progress: false })
    .onStepEnter(({ element }) => activateStep(element));
  window.addEventListener("resize", () => {
    scroller.resize();
    drawCurrentStep();
  });
  activateStep(steps[0]);
}

function renderHeroFacts() {
  const facts = [
    { value: data.graphs.length, label: "graphs in the evidence set" },
    { value: data.algorithms.length, label: "graph algorithms" },
    { value: data.machine.hardwareThreads, label: "hardware threads" },
  ];
  const container = $("#hero-facts");
  container.replaceChildren(
    ...facts.map((fact) => {
      const wrapper = document.createElement("div");
      wrapper.className = "fact-chip";
      const value = document.createElement("strong");
      value.textContent = d3.format(",")(fact.value);
      const label = document.createElement("span");
      label.textContent = fact.label;
      wrapper.append(value, label);
      return wrapper;
    }),
  );
}

function renderEvidence() {
  const grid = $("#evidence-grid");
  const graphs = data.graphs;
  const machine = data.machine;
  const rmatId = graphs.find((graph) => graph.label === "R-MAT")?.id;
  const liveJournalId = graphs.find((graph) => graph.label === "LiveJournal")?.id;
  const mainBfs = data.performance.find(
    (row) => row.graph === rmatId && row.algorithm === "bfs" && row.threads === data.threads.at(-1),
  );
  const liveJournalPrThreads = data.performance
    .filter(
      (row) =>
        row.graph === liveJournalId &&
        row.algorithm === "prdelta",
    )
    .map((row) => row.threads);
  const ljRange = data.variability.ranges.find((row) => row.graph === "LiveJournal");
  const bandwidth = machine.bandwidth;
  const maxBandwidth = d3.max(bandwidth, (row) => row.gigabytesPerSecond);

  const cards = [
    {
      title: "The evidence set",
      content: `${graphs
        .map(
          (graph) =>
            `${graph.label}: ${d3.format(",")(graph.nodes)} vertices, ${d3.format(",")(graph.edges)} edges · ${graph.topology}`,
        )
        .join(" · ")}.`,
      extra: "Graph metadata comes from the same benchmark CSVs as the timings.",
    },
    {
      title: "The measurement contract",
      content: `${data.correctnessGate.bfs} ${data.correctnessGate.pagerankDelta}`,
      extra: "Speedup compares with sequential time, efficiency accounts for the worker count, and regret compares with the best measured configuration.",
    },
    {
      title: "A striking BFS case",
      value: mainBfs ? `${formatNumber(mainBfs.speedup)}×` : "Not recorded",
      content: mainBfs
        ? `R-MAT baseline-relative speedup at p=${mainBfs.threads}. The hybrid can do less work than the direction-static baseline.`
        : "The selected graph and thread count are not present in the passing data.",
      extra: mainBfs?.selfSpeedup != null
        ? `Self-relative speedup in the chosen layer: ${formatNumber(mainBfs.selfSpeedup)}×.`
        : "",
    },
    {
      title: "Where the machine bends",
      content: `${machine.cpu} · ${machine.hardwareThreads} hardware threads · ${machine.memory} RAM · ${machine.numaNodes} NUMA node.`,
      extra: machine.simdNames.join("; "),
      bandwidthNote: `PageRankDelta bandwidth reaches ${formatNumber(maxBandwidth, 1)} GB/s in the recorded STREAM data.`,
    },
    {
      title: "PageRankDelta provenance",
      content: data.caveats[0],
      extra: "The LiveJournal scaling series is a separate benchmark run; other PageRankDelta rows retain their documented v3 provenance.",
    },
    {
      title: "LiveJournal scaling coverage",
      content: liveJournalPrThreads.length
        ? `LiveJournal PageRankDelta is recorded at p=${liveJournalPrThreads.join(", ")} in a separate three-trial run; only measured thread counts are shown.`
        : "LiveJournal PageRankDelta measurements are not present in the current data.",
      extra: "All candidate measurements passed the PageRankDelta correctness gate before timing.",
    },
    {
      title: "A range, not a magic millisecond",
      content: ljRange
        ? `LiveJournal BFS p=${data.variability.threads} best-time range: ${formatNumber(ljRange.minimumMs, 3)}–${formatNumber(ljRange.maximumMs, 3)} ms.`
        : "The variability summary is unavailable.",
      extra: `Identical-code ${machine.environment} noise is reported as ${data.variability.noisePercent.minimum}–${data.variability.noisePercent.maximum}%.`,
    },
  ];

  grid.replaceChildren(
    ...cards.map((card) => {
      const article = document.createElement("article");
      article.className = "evidence-card";
      const heading = document.createElement("h3");
      heading.textContent = card.title;
      article.append(heading);
      if (card.value) {
        const value = document.createElement("strong");
        value.className = "big-value";
        value.textContent = card.value;
        article.append(value);
      }
      const content = document.createElement("p");
      content.textContent = card.content;
      article.append(content);
      if (card.extra) {
        const extra = document.createElement("p");
        extra.textContent = card.extra;
        article.append(extra);
      }
      if (card.bandwidthNote) {
        const note = document.createElement("p");
        note.textContent = card.bandwidthNote;
        article.append(note);
      }
      if (card.title === "Where the machine bends") {
        article.append(drawMiniBandwidth(bandwidth));
      }
      return article;
    }),
  );
}

function drawMiniBandwidth(records) {
  const node = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  node.setAttribute("viewBox", `0 0 ${SVG_WIDTH} 140`);
  node.setAttribute("role", "img");
  node.setAttribute(
    "aria-label",
    `Memory bandwidth ranges from ${formatNumber(d3.min(records, (row) => row.gigabytesPerSecond), 1)} to ${formatNumber(d3.max(records, (row) => row.gigabytesPerSecond), 1)} gigabytes per second.`,
  );
  const chart = d3.select(node);
  const x = d3
    .scalePoint()
    .domain(records.map((row) => row.threads))
    .range([45, 600]);
  const y = d3
    .scaleLinear()
    .domain([0, d3.max(records, (row) => row.gigabytesPerSecond) * 1.15])
    .range([112, 14]);
  chart
    .append("path")
    .datum(records)
    .attr("fill", "none")
    .attr("stroke", chartColors.layer1)
    .attr("stroke-width", 3)
    .attr("d", d3.line().x((row) => x(row.threads)).y((row) => y(row.gigabytesPerSecond)));
  chart
    .selectAll("circle")
    .data(records)
    .join("circle")
    .attr("cx", (row) => x(row.threads))
    .attr("cy", (row) => y(row.gigabytesPerSecond))
    .attr("r", 5)
    .attr("fill", chartColors.layer1);
  chart
    .selectAll(".mini-label")
    .data(records)
    .join("text")
    .attr("class", "chart-label mini-label")
    .attr("x", (row) => x(row.threads))
    .attr("y", (row) => y(row.gigabytesPerSecond) - 9)
    .attr("text-anchor", "middle")
    .text((row) => formatNumber(row.gigabytesPerSecond, 1));
  return node;
}

function renderSources() {
  $("#memory-capacity").textContent = data.machine.memory;
  $("#environment-name").textContent = data.machine.environment;
  sourceList.replaceChildren(
    ...data.sources.map((source) => {
      const item = document.createElement("li");
      item.textContent = source;
      return item;
    }),
  );
  $("#provenance-note").textContent =
    "Only passing rows are included in the plotted comparisons. PageRankDelta timing provenance and the held-out family caveat are described above.";
}

function renderFormulas() {
  const container = $("#metric-formulas");
  const rows = Object.entries(data.metrics).map(([name, expression]) => {
    const row = document.createElement("div");
    row.className = "metric-formula";
    const label = document.createElement("span");
    label.textContent = name;
    const equation = document.createElement("span");
    equation.className = "formula";
    equation.textContent = `$$${expression}$$`;
    row.append(label, equation);
    return row;
  });
  container.replaceChildren(...rows);
  if (window.renderMathInElement) {
    window.renderMathInElement(container, {
      delimiters: [
        { left: "$$", right: "$$", display: true },
        { left: "$", right: "$", display: false },
      ],
      throwOnError: false,
    });
  }
}

function setupReadingProgress() {
  const fill = $("#reading-progress-fill");
  let frame = null;
  const update = () => {
    frame = null;
    const scrollable = document.documentElement.scrollHeight - window.innerHeight;
    const progress = scrollable > 0 ? window.scrollY / scrollable : 0;
    fill.style.transform = `scaleX(${Math.max(0, Math.min(1, progress))})`;
  };
  const scheduleUpdate = () => {
    if (frame !== null) return;
    frame = window.requestAnimationFrame(update);
  };

  window.addEventListener("scroll", scheduleUpdate, { passive: true });
  window.addEventListener("resize", scheduleUpdate);
  scheduleUpdate();
}

function setupThemeToggle() {
  const button = $("#theme-toggle");
  const icon = button.querySelector(".theme-toggle-icon");
  const label = button.querySelector(".theme-toggle-label");
  const updateThemeLabel = () => {
    const isDark = document.documentElement.dataset.theme === "dark";
    button.setAttribute(
      "aria-label",
      `Switch to ${isDark ? "light" : "dark"} color theme`,
    );
    icon.textContent = isDark ? "☾" : "☼";
    label.textContent = isDark ? "Dark theme" : "Light theme";
  };

  updateThemeLabel();
  button.addEventListener("click", () => {
    const isDark = document.documentElement.dataset.theme === "dark";
    document.documentElement.dataset.theme = isDark ? "light" : "dark";
    updateThemeLabel();
    chartColors = readChartColors();
    renderEvidence();
    drawCurrentStep();
    drawFrontier();
    drawPageRank();
    teachingWidgets?.redraw();
  });
}

function makeDataTable(captionText, headers, rows) {
  const table = document.createElement("table");
  table.className = "data-table";
  const caption = document.createElement("caption");
  caption.textContent = captionText;
  table.append(caption);

  const thead = document.createElement("thead");
  const headerRow = document.createElement("tr");
  for (const headerText of headers) {
    const header = document.createElement("th");
    header.scope = "col";
    header.textContent = headerText;
    headerRow.append(header);
  }
  thead.append(headerRow);
  table.append(thead);

  const tbody = document.createElement("tbody");
  for (const values of rows) {
    const row = document.createElement("tr");
    for (const value of values) {
      const cell = document.createElement("td");
      if (value instanceof Node) {
        cell.append(value);
      } else {
        cell.textContent = String(value);
      }
      row.append(cell);
    }
    tbody.append(row);
  }
  table.append(tbody);
  return table;
}

function configCell(config) {
  if (!config) {
    const missing = document.createElement("span");
    missing.className = "missing-measurement";
    missing.textContent = "Not measured";
    return missing;
  }
  const code = document.createElement("code");
  code.textContent = config;
  return code;
}

function initializeRouterLab(routerData, scalingData, ablationData) {
  const graphSelect = $("#router-graph-choice");
  const algorithmSelect = $("#router-algorithm-choice");
  const threadsSelect = $("#router-lab-threads");
  const averageInput = $("#router-average-degree");
  const skewInput = $("#router-skew");
  const skewOutput = $("#router-skew-value");
  const classification = $("#router-classification");
  const cards = $("#router-rule-grid");
  const summaryContainer = $("#router-summary-table");

  setOptions(
    graphSelect,
    data.graphs.map((graph) => ({ value: graph.id, label: graph.label })),
    data.graphs.find((graph) => graph.label === "R-MAT")?.id || data.graphs[0]?.id || "",
  );
  const graphMetrics = (graphId) => data.graphs.find((graph) => graph.id === graphId);

  function setMetricControls(graph) {
    if (!graph) return;
    averageInput.value = String(graph.averageDegree);
    const logSkew = Math.log10(Math.max(1, graph.skew));
    skewInput.value = String(Math.max(0, Math.min(4, logSkew)));
    render();
  }

  function renderSummary() {
    const rows = [];
    for (const [dataset, routerStats] of Object.entries(routerData.aggregates)) {
      for (const router of ["L3-measured", "L3-spec", "L3-v3"]) {
        const stats = routerStats[router];
        if (!stats) continue;
        rows.push([
          dataset === "in-sample" ? "In-sample" : "Held-out",
          router,
          d3.format(",")(stats.cases),
          d3.format(".3f")(stats.geomean_regret),
          d3.format(".3f")(stats.worst_regret),
        ]);
      }
    }
    summaryContainer.replaceChildren(
      makeDataTable(
        "Router regret aggregates, separated by evaluation set.",
        ["Evaluation set", "Router", "Cases", "Geometric-mean regret", "Worst regret"],
        rows,
      ),
    );
  }

  function render() {
    const rawAverageDegree = averageInput.value.trim();
    const avg_deg = Number(rawAverageDegree);
    const skew = 10 ** Number(skewInput.value);
    skewOutput.value = d3.format(",.3~g")(skew);
    skewOutput.textContent = d3.format(",.3~g")(skew);
    skewInput.setAttribute("aria-valuetext", `degree skew ${d3.format(",.3~g")(skew)}`);
    if (rawAverageDegree === "" || !Number.isFinite(avg_deg) || avg_deg < 0) {
      classification.textContent = "Enter a non-negative average degree to classify this graph.";
      cards.replaceChildren();
      return;
    }

    const metrics = { avg_deg, skew };
    const topology = window.GraphRouter.classify(metrics);
    const topologyText = topology === "UniformLowDegree"
      ? "uniform-low-degree"
      : topology === "Skewed"
        ? "skewed"
        : "moderate";
    classification.textContent =
      `Classification: ${topologyText}. The rule uses average degree and max/average degree skew; it is a topology heuristic, not a guarantee of speed.`;

    const algorithm = algorithmSelect.value;
    const threads = Number(threadsSelect.value);
    const graph = graphMetrics(graphSelect.value);
    const recorded = routerData.records.find(
      (record) =>
        record.graph === graphSelect.value &&
        record.algorithm === algorithm &&
        record.threads === threads,
    );
    const routeRules = [
      { id: "L3-measured", label: "Measured rule", fn: window.GraphRouter.route_measured, color: "var(--s-measured)" },
      { id: "L3-spec", label: "Specification rule", fn: window.GraphRouter.route_spec, color: "var(--s-spec)" },
      { id: "L3-v3", label: "v3 rule", fn: window.GraphRouter.route_v3, color: "var(--s-router)" },
    ];
    cards.replaceChildren(
      ...routeRules.map(({ id, label, fn, color }) => {
        const route = fn(metrics, algorithm, threads);
        const article = document.createElement("article");
        article.className = "router-rule-card";
        article.style.setProperty("--router-color", color);
        const heading = document.createElement("h3");
        heading.textContent = label;
        const simulated = document.createElement("p");
        simulated.append(
          document.createTextNode("For these metrics: "),
          Object.assign(document.createElement("strong"), {
            textContent: `${route.layer} · ${route.parallelization.replaceAll("-", " ")}`,
          }),
        );
        const config = document.createElement("p");
        config.append(configCell(route.config));
        const reason = document.createElement("p");
        reason.textContent = route.reason;
        const picked = recorded?.picks.find((pick) => pick.router === id);
        const measured = document.createElement("p");
        if (picked) {
          measured.textContent =
            `Recorded config: ${picked.config}. Regret ${d3.format(".3f")(picked.regret)} at ${d3.format(",.3f")(picked.min_ms)} ms on ${graph?.label || graphSelect.value}.${picked.config !== route.config ? " This differs from the selector rule implemented in the source header." : ""}`;
        } else {
          measured.className = "missing-measurement";
          measured.textContent = `No recorded ${label.toLowerCase()} result for this graph, algorithm, and thread count.`;
        }
        article.append(heading, simulated, config, reason, measured);
        return article;
      }),
    );
  }

  graphSelect.addEventListener("change", () => setMetricControls(graphMetrics(graphSelect.value)));
  algorithmSelect.addEventListener("change", render);
  threadsSelect.addEventListener("change", render);
  averageInput.addEventListener("input", render);
  skewInput.addEventListener("input", render);
  setMetricControls(graphMetrics(graphSelect.value));
  renderSummary();

  const tableGraphSelect = $("#table-graph-choice");
  const tableAlgorithmSelect = $("#table-algorithm-choice");
  const tableThreadsSelect = $("#table-threads-choice");
  setOptions(
    tableGraphSelect,
    data.graphs.map((graph) => ({ value: graph.id, label: graph.label })),
    graphSelect.value,
  );

  function renderCandidateTable() {
    const graphId = tableGraphSelect.value;
    const algorithm = tableAlgorithmSelect.value;
    const threads = Number(tableThreadsSelect.value);
    const group = ablationData.records.find(
      (record) =>
        record.graph === graphId &&
        record.algorithm === algorithm &&
        record.threads === threads,
    );
    const scalingRecord = scalingData.records.find(
      (record) =>
        record.graph === graphId &&
        record.algorithm === algorithm &&
        record.threads === threads,
    );
    const routerRecord = routerData.records.find(
      (record) =>
        record.graph === graphId &&
        record.algorithm === algorithm &&
        record.threads === threads,
    );
    const candidates = group?.candidates || [];
    const baseline = candidates.find((candidate) => candidate.layer === "Baseline");
    const bestLayer = (layer) =>
      candidates
        .filter((candidate) => candidate.layer === layer)
        .sort((left, right) => left.min_ms - right.min_ms)[0];
    const layer1 = bestLayer("L1");
    const layer2 = bestLayer("L2");
    const tableRows = [];
    const addCandidate = (label, candidate, minMs = candidate?.min_ms, stats = null) => {
      const speedup = stats?.speedup ??
        (minMs == null || !group ? null : group.sequential_ms / minMs);
      const efficiency = stats?.efficiency ??
        (speedup == null ? null : speedup / threads);
      tableRows.push([
        label,
        configCell(candidate?.config),
        minMs == null ? "Not measured" : d3.format(",.3f")(minMs),
        candidate?.median_ms == null ? "Not measured" : d3.format(",.3f")(candidate.median_ms),
        speedup == null ? "Not measured" : d3.format(".3f")(speedup),
        efficiency == null ? "Not measured" : d3.format(".3f")(efficiency),
      ]);
    };
    addCandidate(
      "Sequential baseline",
      baseline,
      baseline?.min_ms,
      baseline ? { speedup: 1, efficiency: 1 / threads } : null,
    );
    addCandidate("Best Layer 1", layer1, layer1?.min_ms, scalingRecord?.candidates.L1);
    addCandidate("Best Layer 2", layer2, layer2?.min_ms, scalingRecord?.candidates.L2);
    for (const [routerId, label] of [
      ["L3-measured", "Router · measured"],
      ["L3-spec", "Router · spec"],
      ["L3-v3", "Router · v3"],
    ]) {
      const pick = routerRecord?.picks.find((candidate) => candidate.router === routerId);
      const measuredCandidate = candidates.find((candidate) => candidate.config === pick?.config);
    addCandidate(label, measuredCandidate, pick?.min_ms);
    }
    const caption =
      `Best passing candidates for ${data.graphs.find((graph) => graph.id === graphId)?.label || graphId}, ${algorithm === "bfs" ? "BFS" : "PageRankDelta"}, p=${threads}.`;
    $("#candidate-table-container").replaceChildren(
      makeDataTable(
        caption,
        [
          "Candidate",
          "Configuration",
          "Minimum time (ms)",
          "Median time (ms)",
          "Sequential/min speedup",
          "Efficiency",
        ],
        tableRows,
      ),
    );
  }

  [tableGraphSelect, tableAlgorithmSelect, tableThreadsSelect].forEach((select) =>
    select.addEventListener("change", renderCandidateTable),
  );
  renderCandidateTable();
  return { redraw: render };
}

function renderConclusions(siteData) {
  const { scaling, router, hardware, variability } = siteData;
  const maxThreads = d3.max(scaling.records, (record) => record.threads);
  const pagerankRecords = scaling.records.filter(
    (record) => record.algorithm === "prdelta" && record.threads === maxThreads,
  );
  const fastestPageRank = pagerankRecords
    .flatMap((record) =>
      Object.entries(record.candidates).map(([layer, candidate]) => ({
        graph: record.graph,
        layer,
        ...candidate,
      })),
    )
    .sort((left, right) => right.speedup - left.speedup)[0];
  const rmatBfs = scaling.records.find(
    (record) =>
      record.graph === "rmat:18:16" &&
      record.algorithm === "bfs" &&
      record.threads === maxThreads,
  );
  const rmatBest = rmatBfs
    ? Object.entries(rmatBfs.candidates)
      .map(([layer, candidate]) => ({ layer, ...candidate }))
      .sort((left, right) => right.speedup - left.speedup)[0]
    : null;
  const rmatOneThread = rmatBest
    ? scaling.records.find(
      (record) =>
        record.graph === "rmat:18:16" &&
        record.algorithm === "bfs" &&
        record.threads === 1,
    )
    : null;
  const selfRelative = rmatBest && rmatOneThread?.candidates[rmatBest.layer]
    ? rmatOneThread.candidates[rmatBest.layer].min_ms / rmatBest.min_ms
    : null;
  const inSampleV3 = router.aggregates["in-sample"]?.["L3-v3"];
  const heldOutV3 = router.aggregates["held-out"]?.["L3-v3"];
  const bandwidthOne = hardware.bandwidth_gbps.find((record) => record.threads === 1);
  const bandwidthFour = hardware.bandwidth_gbps.find((record) => record.threads === 4);
  const liveJournalRange = variability.ranges.find((record) => record.graph === "LiveJournal");
  const graphLabel = (graphId) =>
    data.graphs.find((graph) => graph.id === graphId)?.label || graphId;

  const findings = [
    {
      title: "PageRankDelta's strongest recorded scaling",
      value: fastestPageRank
        ? `${d3.format(".2f")(fastestPageRank.speedup)}×`
        : "Not measured",
      text: fastestPageRank
        ? `Best p=${maxThreads} result: ${graphLabel(fastestPageRank.graph)} on ${fastestPageRank.layer}.`
        : "No PageRankDelta p=8 result is available.",
    },
    {
      title: "BFS speedup needs a work caveat",
      value: rmatBest ? `${d3.format(".2f")(rmatBest.speedup)}×` : "Not measured",
      text: rmatBest && selfRelative !== null
        ? `R-MAT BFS baseline-relative at p=${maxThreads}; same-layer T(1)/T(p) is ${d3.format(".2f")(selfRelative)}×. The hybrid switches direction while the sequential baseline does not, so part of the gain is less work rather than parallelism alone.`
        : "No matching R-MAT BFS comparison is available.",
    },
    {
      title: "Router v3 regret, kept in and out of sample",
      value: inSampleV3 && heldOutV3
        ? `${d3.format(".3f")(inSampleV3.geomean_regret)} / ${d3.format(".3f")(heldOutV3.geomean_regret)}`
        : "Not measured",
      text: "Geometric-mean regret for in-sample / held-out cases; 1.0 is the oracle lower bound.",
    },
    {
      title: "Measured bandwidth approaches a plateau",
      value: bandwidthOne && bandwidthFour
        ? `${d3.format(".1f")(bandwidthOne.gbps)} → ${d3.format(".1f")(bandwidthFour.gbps)} GB/s`
        : "Not measured",
      text: "Recorded memory bandwidth from one to four threads on a single-NUMA-node machine.",
    },
    {
      title: "Run-to-run timing is a range",
      value: liveJournalRange
        ? `${d3.format(",.1f")(liveJournalRange.min_ms)}–${d3.format(",.1f")(liveJournalRange.max_ms)} ms`
        : "Not measured",
      text: `LiveJournal BFS p=${variability.threads} across recorded runs; identical-code WSL2 variation is ${variability.noise_percent.min}–${variability.noise_percent.max}%.`,
    },
  ];

  $("#key-findings").replaceChildren(
    ...findings.map((finding) => {
      const article = document.createElement("article");
      article.className = "evidence-card";
      const heading = document.createElement("h3");
      heading.textContent = finding.title;
      const value = document.createElement("strong");
      value.className = "big-value";
      value.textContent = finding.value;
      const description = document.createElement("p");
      description.textContent = finding.text;
      article.append(heading, value, description);
      return article;
    }),
  );

  const prThreads = scaling.records
    .filter((record) =>
      record.graph === "data/soc-LiveJournal1.txt" && record.algorithm === "prdelta",
    )
    .map((record) => record.threads)
    .sort((left, right) => left - right);
  const limitations = [
    `${data.caveats[3]} Available memory for this study: ${hardware.memory}.`,
    `LiveJournal PageRankDelta scaling is recorded at p=${prThreads.join(", ") || "none"} from a separate three-trial run; other PageRankDelta rows retain their documented v3 provenance.`,
    data.caveats[0],
    `${data.caveats[1]} The held-out roadNet-CA graph is a second road graph, not independent evidence for a new family.`,
    `The timing environment is ${data.machine.environment} on a hybrid performance/efficiency-core CPU; host scheduling and virtualization add noise. The variability report estimates ${variability.noise_percent.min}–${variability.noise_percent.max}% run-to-run variation.`,
    "Pure DensePull BFS was omitted from the focused USAroad run because its high diameter makes repeated whole-graph scans costly.",
    "Grid-like and intermediate-skew graphs remain untested; the router thresholds should not be treated as universal.",
  ];
  const list = $("#limitations-list");
  list.replaceChildren(
    ...limitations.map((text) => {
      const item = document.createElement("li");
      item.textContent = text;
      return item;
    }),
  );
}

async function initialize() {
  if (!window.d3) {
    throw new Error("D3 did not load from its pinned CDN URL.");
  }
  const dataFiles = [
    "study",
    "router",
    "scaling",
    "ablation",
    "hardware",
    "variability",
    "meta",
  ];
  const responses = await Promise.all(
    dataFiles.map((name) => fetch(`./data/${name}.json`)),
  );
  for (const [index, response] of responses.entries()) {
    if (!response.ok) {
      throw new Error(`${dataFiles[index]}.json returned HTTP ${response.status}.`);
    }
  }
  const [
    studyData,
    routerData,
    scalingData,
    ablationData,
    hardwareData,
    variabilityData,
    metaData,
  ] = await Promise.all(
    responses.map((response) => response.json()),
  );
  data = studyData;
  siteDatasets = {
    router: routerData,
    scaling: scalingData,
    ablation: ablationData,
    hardware: hardwareData,
    variability: variabilityData,
    meta: metaData,
  };
  if (!Number.isInteger(data.bfsSchedule?.serialCutoffEdges)) {
    throw new Error("The study JSON is missing the BFS serial edge cutoff.");
  }
  $("#serial-cutoff-value").textContent = d3.format(",")(data.bfsSchedule.serialCutoffEdges);
  const buildInfo = $("#site-build-info");
  buildInfo.replaceChildren(
    document.createTextNode(`Data built ${siteDatasets.meta.build_date} · source commit `),
  );
  const commitLink = document.createElement("a");
  commitLink.href = `https://github.com/sincera315/PDC-Research-Project-UNI/commit/${siteDatasets.meta.git_commit}`;
  commitLink.textContent = siteDatasets.meta.git_commit;
  buildInfo.append(commitLink, document.createTextNode("."));
  initializeControls();
  renderHeroFacts();
  renderEvidence();
  renderSources();
  renderFormulas();
  renderConclusions(siteDatasets);
  setupReadingProgress();
  teachingWidgets = setupTeachingWidgets();
  setupFrontierSimulation();
  setupPageRankLab();
  initializeRouterLab(
    siteDatasets.router,
    siteDatasets.scaling,
    siteDatasets.ablation,
  );
  setupThemeToggle();
  setupScrollytelling();
}

initialize().catch(showLoadError);
