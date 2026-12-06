const csrNodes = [
  { id: 0, x: 70, y: 75 },
  { id: 1, x: 190, y: 45 },
  { id: 2, x: 190, y: 145 },
  { id: 3, x: 310, y: 45 },
  { id: 4, x: 310, y: 145 },
  { id: 5, x: 310, y: 255 },
  { id: 6, x: 425, y: 105 },
  { id: 7, x: 425, y: 245 },
];

const csrEdges = [
  [0, 1], [0, 2],
  [1, 3], [1, 4],
  [2, 4], [2, 5],
  [3, 6],
  [4, 6], [4, 7],
  [5, 7],
  [6, 7],
];

const csrOffsets = [0, 2, 4, 6, 7, 9, 10, 11, 11];
const csrEdgeList = [1, 2, 3, 4, 4, 5, 6, 6, 7, 7, 7];
const csrAdjacency = csrNodes.map(({ id }) =>
  csrEdges.filter(([source]) => source === id).map(([, target]) => target),
);

const csrSteps = [
  {
    label: "Graph",
    explanation: "This small directed graph is illustrative, not part of the benchmark suite. An arrow u → v means that v is an outgoing neighbour of u.",
    status: "Start with the graph. Advance to group outgoing edges by source.",
  },
  {
    label: "Group by source",
    explanation: "CSR stores each vertex's outgoing neighbours together, in vertex order. The outgoing edges of vertex 0 form the first group in this example.",
    status: "The highlighted arrows leave vertex 0; each source gets one contiguous neighbour list.",
  },
  {
    label: "Build offsets",
    explanation: "The offsets array records where every vertex's neighbour list begins. Its final entry equals the total number of stored edges.",
    status: "Offsets mark the boundary before each source's neighbours in the edge array.",
  },
  {
    label: "Build edges",
    explanation: "The edges array stores neighbour IDs in the same source-grouped order. Repeated IDs are valid: different vertices can point to the same destination.",
    status: "Each value is a neighbour vertex ID; its index is an edge slot.",
  },
  {
    label: "Read a neighbour list",
    explanation: "For vertex 4, read edge slots from offsets[4] up to, but not including, offsets[5]. The same half-open range rule works for every vertex.",
    status: "Vertex 4 reads edges[offsets[4] .. offsets[5]); its neighbours are 6 and 7.",
  },
  {
    label: "Run BFS",
    explanation: "BFS starts with vertex 0 at level 0. Each advance discovers the next frontier, assigning every newly reached vertex its shortest-path distance in edges.",
    status: "Level 0 starts at vertex 0. Advance to discover the next BFS frontier.",
  },
];

const layer1Degrees = [
  1, 1, 1, 2, 1, 2, 3, 1,
  1, 4, 1, 2, 5, 1, 2, 1,
  8, 1, 2, 3, 1, 4, 12, 2,
  1, 1, 5, 2, 1, 3, 2, 1,
];

const svgNamespace = "http://www.w3.org/2000/svg";
const reducedMotion = () =>
  window.matchMedia("(prefers-reduced-motion: reduce)").matches;

function cssColor(variable) {
  return getComputedStyle(document.documentElement).getPropertyValue(variable).trim();
}

function initializeCsrLab() {
  const svg = d3.select("#csr-visual");
  const explanation = document.querySelector("#csr-explanation");
  const status = document.querySelector("#csr-status");
  const stageLabel = document.querySelector("#csr-stage-label");
  const previous = document.querySelector("#csr-previous");
  const next = document.querySelector("#csr-next");
  const offsetsBlock = document.querySelector("#csr-offsets-block");
  const edgesBlock = document.querySelector("#csr-edges-block");
  const workspace = document.querySelector(".csr-workspace");
  let stage = 0;
  let levels = Array(csrNodes.length).fill(null);
  let frontier = [];
  let bfsDone = false;

  svg.selectAll("defs, g").remove();
  const defs = svg.append("defs");
  defs
    .append("marker")
    .attr("id", "csr-arrow")
    .attr("viewBox", "0 0 10 10")
    .attr("refX", 8)
    .attr("refY", 5)
    .attr("markerWidth", 6)
    .attr("markerHeight", 6)
    .attr("orient", "auto-start-reverse")
    .append("path")
    .attr("d", "M 0 0 L 10 5 L 0 10 z")
    .attr("fill", "var(--ink-2)");

  const nodeById = new Map(csrNodes.map((node) => [node.id, node]));
  const edgeLayer = svg.append("g").attr("class", "csr-edge-layer");
  const edgeSelection = edgeLayer
    .selectAll("line")
    .data(csrEdges)
    .join("line")
    .attr("class", "csr-edge")
    .attr("x1", ([source, target]) => {
      const start = nodeById.get(source);
      const end = nodeById.get(target);
      const angle = Math.atan2(end.y - start.y, end.x - start.x);
      return start.x + Math.cos(angle) * 20;
    })
    .attr("y1", ([source, target]) => {
      const start = nodeById.get(source);
      const end = nodeById.get(target);
      const angle = Math.atan2(end.y - start.y, end.x - start.x);
      return start.y + Math.sin(angle) * 20;
    })
    .attr("x2", ([source, target]) => {
      const start = nodeById.get(source);
      const end = nodeById.get(target);
      const angle = Math.atan2(end.y - start.y, end.x - start.x);
      return end.x - Math.cos(angle) * 23;
    })
    .attr("y2", ([source, target]) => {
      const start = nodeById.get(source);
      const end = nodeById.get(target);
      const angle = Math.atan2(end.y - start.y, end.x - start.x);
      return end.y - Math.sin(angle) * 23;
    })
    .attr("marker-end", "url(#csr-arrow)");

  const nodeLayer = svg.append("g").attr("class", "csr-node-layer");
  const nodeSelection = nodeLayer
    .selectAll("g")
    .data(csrNodes)
    .join("g")
    .attr("class", "csr-node")
    .attr("transform", (node) => `translate(${node.x},${node.y})`);
  nodeSelection.append("circle").attr("class", "csr-node-ring").attr("r", 25);
  nodeSelection.append("circle").attr("class", "csr-node-shape").attr("r", 18);
  nodeSelection
    .append("text")
    .attr("class", "csr-node-id")
    .attr("y", 1)
    .text((node) => node.id);
  nodeSelection
    .append("text")
    .attr("class", "csr-node-level")
    .attr("y", 36);

  function renderArray(containerId, values, activeIndexes = new Set()) {
    const container = document.getElementById(containerId);
    container.replaceChildren(
      ...values.map((value, index) => {
        const cell = document.createElement("span");
        cell.className = `csr-array-cell${activeIndexes.has(index) ? " is-highlighted" : ""}`;
        const sub = document.createElement("small");
        sub.textContent = String(index);
        const strong = document.createElement("strong");
        strong.textContent = String(value);
        cell.append(sub, strong);
        return cell;
      }),
    );
  }

  function initializeBfs() {
    levels = Array(csrNodes.length).fill(null);
    levels[0] = 0;
    frontier = [0];
    bfsDone = false;
  }

  function render() {
    const current = csrSteps[stage];
    stageLabel.textContent = current.label;
    explanation.textContent = current.explanation;
    status.textContent = stage === 5 && frontier.length
      ? `Level ${levels[frontier[0]]} frontier: ${frontier.join(", ")}. Advance to discover the next level.`
      : stage === 5 && bfsDone
        ? "BFS is complete for this illustrative graph. Unreached vertices would remain unassigned."
        : current.status;

    offsetsBlock.hidden = stage < 2;
    edgesBlock.hidden = stage < 3;
    workspace.classList.toggle("has-arrays", stage >= 2);
    const selectedOffsets = stage === 4 ? new Set([4, 5]) : new Set();
    const selectedEdges = stage === 4 ? new Set([7, 8]) : new Set();
    renderArray("csr-offsets", csrOffsets, selectedOffsets);
    renderArray("csr-edges", csrEdgeList, selectedEdges);
    previous.disabled = stage === 0;
    next.disabled = stage === 5 && bfsDone;
    next.textContent = stage < 5 ? "Next step" : bfsDone ? "BFS complete" : "Advance BFS level";

    const transition = reducedMotion() ? null : d3.transition().duration(260);
    const edges = edgeSelection
      .classed("is-emphasized", (edge) =>
        stage === 1 ? edge[0] === 0 : stage === 4 ? edge[0] === 4 : false,
      )
      .classed("is-frontier-edge", (edge) =>
        stage === 5 && frontier.some((source) => edge[0] === source),
      );
    if (transition) {
      edges.transition(transition).style("opacity", (edge) =>
        stage === 1 && edge[0] !== 0 ? 0.25 : 1,
      );
    } else {
      edges.style("opacity", (edge) =>
        stage === 1 && edge[0] !== 0 ? 0.25 : 1,
      );
    }

    nodeSelection
      .classed("is-frontier", (node) => stage === 5 && frontier.includes(node.id))
      .classed("is-selected-source", (node) =>
        stage === 1 ? node.id === 0 : stage === 4 ? node.id === 4 : false,
      )
      .select(".csr-node-level")
      .text((node) => levels[node.id] === null ? "" : `L${levels[node.id]}`);

    nodeSelection
      .select(".csr-node-shape")
      .interrupt()
      .transition()
      .duration(reducedMotion() ? 0 : 260)
      .attr("fill", (node) => {
        if (levels[node.id] === null) return cssColor("--surface");
        return levels[node.id] % 2 === 0
          ? cssColor("--s-layer1")
          : cssColor("--s-layer2");
      });

    document.querySelector("#csr-svg-description").textContent =
      stage === 5
        ? `Illustrative eight-vertex graph. BFS levels currently assigned: ${levels.map((level, id) => level === null ? `vertex ${id} unreached` : `vertex ${id} level ${level}`).join(", ")}.`
        : `Illustrative eight-vertex directed graph, currently showing the ${current.label.toLowerCase()} step.`;
  }

  function advanceBfs() {
    const nextFrontier = new Set();
    for (const source of frontier) {
      for (const target of csrAdjacency[source]) {
        if (levels[target] === null) nextFrontier.add(target);
      }
    }
    if (nextFrontier.size === 0) {
      frontier = [];
      bfsDone = true;
      return;
    }
    const nextLevel = levels[frontier[0]] + 1;
    frontier = [...nextFrontier].sort((a, b) => a - b);
    for (const vertex of frontier) levels[vertex] = nextLevel;
  }

  previous.addEventListener("click", () => {
    if (stage === 5) initializeBfs();
    stage = Math.max(0, stage - 1);
    render();
  });
  next.addEventListener("click", () => {
    if (stage < 5) {
      stage += 1;
      if (stage === 5) initializeBfs();
    } else {
      advanceBfs();
    }
    render();
  });
  document.querySelector("#csr-reset").addEventListener("click", () => {
    stage = 0;
    initializeBfs();
    render();
  });
  initializeBfs();
  render();
  return render;
}

function initializeLayer1Lab() {
  const slider = document.querySelector("#worker-count");
  const output = document.querySelector("#worker-count-value");
  const status = document.querySelector("#thread-balance-status");
  const svg = document.querySelector("#thread-balance-visual");

  function render() {
    const threads = Number(slider.value);
    const staticWork = Array(threads).fill(0);
    const perThreadVertices = Math.ceil(layer1Degrees.length / threads);
    layer1Degrees.forEach((degree, vertex) => {
      staticWork[Math.min(threads - 1, Math.floor(vertex / perThreadVertices))] += degree;
    });

    const totalEdges = layer1Degrees.reduce((sum, degree) => sum + degree, 0);
    const balancedWork = Array(threads).fill(0);
    let edgeIndex = 0;
    for (const degree of layer1Degrees) {
      for (let edge = 0; edge < degree; edge += 1) {
        const worker = Math.min(threads - 1, Math.floor((edgeIndex * threads) / totalEdges));
        balancedWork[worker] += 1;
        edgeIndex += 1;
      }
    }

    output.value = String(threads);
    output.textContent = String(threads);
    svg.querySelectorAll("g").forEach((group) => group.remove());
    const d3svg = d3.select(svg);
    const panels = [
      { title: "Static vertex chunks", work: staticWork, x: 35, color: "var(--s-layer1)" },
      { title: "Edge-balanced chunks", work: balancedWork, x: 405, color: "var(--s-layer2)" },
    ];
    const panelWidth = 315;
    const top = 74;
    const rowHeight = Math.min(36, 245 / threads);
    const maxWork = Math.max(...staticWork, ...balancedWork, 1);

    for (const panel of panels) {
      const group = d3svg.append("g").attr("transform", `translate(${panel.x},0)`);
      group
        .append("text")
        .attr("class", "work-chart-title")
        .attr("x", panelWidth / 2)
        .attr("y", 30)
        .attr("text-anchor", "middle")
        .text(panel.title);
      panel.work.forEach((work, thread) => {
        const y = top + thread * rowHeight;
        group
          .append("text")
          .attr("class", "work-chart-label")
          .attr("x", 0)
          .attr("y", y + rowHeight * 0.65)
          .text(`T${thread}`);
        group
          .append("rect")
          .attr("class", "work-chart-bar")
          .attr("x", 37)
          .attr("y", y + 3)
          .attr("width", Math.max(2, (work / maxWork) * (panelWidth - 105)))
          .attr("height", Math.max(8, rowHeight - 8))
          .attr("fill", panel.color);
        group
          .append("text")
          .attr("class", "work-chart-value")
          .attr("x", 43 + (work / maxWork) * (panelWidth - 105))
          .attr("y", y + rowHeight * 0.65)
          .text(`${work} edges`);
      });
    }

    const staticMean = totalEdges / threads;
    const staticImbalance = Math.max(...staticWork) / staticMean;
    const balancedImbalance = Math.max(...balancedWork) / staticMean;
    status.textContent =
      `At ${threads} ${threads === 1 ? "thread" : "threads"}, static vertex chunks assign up to ${d3.format(".2f")(staticImbalance)}× the average edge work to one thread; edge-balanced chunks assign up to ${d3.format(".2f")(balancedImbalance)}×. Illustrative only.`;
    svg.setAttribute(
      "aria-label",
      `Illustrative work split at ${threads} threads. Static vertex chunks: ${staticWork.join(", ")} edges. Edge-balanced chunks: ${balancedWork.join(", ")} edges.`,
    );
    document.querySelector("#thread-balance-description").textContent =
      `At ${threads} threads, static vertex chunk work is ${staticWork.join(", ")} edges and edge-balanced chunk work is ${balancedWork.join(", ")} edges.`;
  }

  slider.addEventListener("input", render);
  render();
  return render;
}

function initializeLayer2Lab() {
  const packingLength = document.querySelector("#packing-list-length");
  const packingVectors = document.querySelector("#packing-vectors");
  const packingStatus = document.querySelector("#packing-status");
  const binaryOutput = document.querySelector("#vector-binary");
  const idInput = document.querySelector("#vector-neighbour-id");
  const validInput = document.querySelector("#vector-valid");
  const cfreeInput = document.querySelector("#vector-cfree");
  const status = document.querySelector("#vector-message");
  const hexOutput = document.querySelector("#vector-hex");
  const metadataBits = document.querySelector("#vector-metadata-bits");
  const neighbourBits = document.querySelector("#vector-neighbour-bits");
  const maxNeighbour = (1n << 48n) - 1n;
  const flagValid = 1n << 63n;
  const flagCfree = 1n << 62n;

  function renderPacking() {
    const neighbours = Number(packingLength.value);
    const vectorCount = Math.ceil(neighbours / 4);
    const slots = vectorCount * 4;
    const padding = slots - neighbours;
    packingVectors.replaceChildren(
      ...Array.from({ length: vectorCount }, (_, vector) => {
        const block = document.createElement("div");
        block.className = "packing-vector";
        const heading = document.createElement("h4");
        heading.textContent = `Vector ${vector + 1}`;
        const lanes = document.createElement("div");
        lanes.className = "packing-lanes";
        for (let lane = 0; lane < 4; lane += 1) {
          const neighbourIndex = vector * 4 + lane;
          const cell = document.createElement("span");
          cell.className = `packing-lane${neighbourIndex >= neighbours ? " is-padding" : ""}`;
          cell.textContent = neighbourIndex >= neighbours ? "Padding" : `n${neighbourIndex + 1}`;
          lanes.append(cell);
        }
        block.append(heading, lanes);
        return block;
      }),
    );
    packingStatus.textContent =
      `${neighbours} illustrative neighbours use ${vectorCount} four-lane vectors: ${padding} padding ${padding === 1 ? "lane" : "lanes"} out of ${slots} slots (${d3.format(".0f")(padding / slots * 100)}%).`;
  }
  packingLength.addEventListener("change", renderPacking);
  renderPacking();

  function makeBits(container, start, end) {
    container.replaceChildren();
    for (let bit = start; bit >= end; bit -= 1) {
      const cell = document.createElement("span");
      cell.className = "bit-cell";
      cell.dataset.bit = String(bit);
      const index = document.createElement("small");
      index.textContent = String(bit);
      const value = document.createElement("strong");
      value.textContent = "0";
      cell.append(index, value);
      container.append(cell);
    }
  }
  makeBits(metadataBits, 63, 48);
  makeBits(neighbourBits, 47, 0);

  function renderBits() {
    const raw = idInput.value.trim();
    if (!/^\d+$/.test(raw)) {
      status.textContent = "Enter a non-negative whole-number vertex ID.";
      status.classList.add("is-error");
      hexOutput.textContent = "—";
      binaryOutput.textContent = "—";
      metadataBits.querySelectorAll(".bit-cell strong").forEach((cell) => (cell.textContent = "0"));
      neighbourBits.querySelectorAll(".bit-cell strong").forEach((cell) => (cell.textContent = "0"));
      return;
    }
    const neighbourId = BigInt(raw);
    if (neighbourId > maxNeighbour) {
      status.textContent = "That ID does not fit in the 48-bit neighbour field.";
      status.classList.add("is-error");
      hexOutput.textContent = "—";
      binaryOutput.textContent = "—";
      metadataBits.querySelectorAll(".bit-cell strong").forEach((cell) => (cell.textContent = "0"));
      neighbourBits.querySelectorAll(".bit-cell strong").forEach((cell) => (cell.textContent = "0"));
      return;
    }

    let packed = neighbourId;
    if (validInput.checked) packed |= flagValid;
    if (cfreeInput.checked) packed |= flagCfree;
    for (const cell of document.querySelectorAll("#vector-metadata-bits .bit-cell, #vector-neighbour-bits .bit-cell")) {
      const bit = BigInt(cell.dataset.bit);
      cell.querySelector("strong").textContent = String((packed >> bit) & 1n);
    }
    status.classList.remove("is-error");
    status.textContent = validInput.checked
      ? "Valid packed element. The high field carries flags and metadata."
      : "Padding example: the valid flag is clear; this lane is ignored.";
    hexOutput.textContent = `0x${packed.toString(16).padStart(16, "0").toUpperCase()}`;
    binaryOutput.textContent = packed.toString(2).padStart(64, "0");
  }

  idInput.addEventListener("input", renderBits);
  validInput.addEventListener("change", renderBits);
  cfreeInput.addEventListener("change", renderBits);
  renderBits();

  const laneSelects = [0, 1, 2, 3].map((lane) =>
    document.querySelector(`#lane-destination-${lane}`),
  );
  laneSelects.forEach((select, lane) => {
    select.replaceChildren(
      ...Array.from({ length: 8 }, (_, id) => {
        const option = document.createElement("option");
        option.value = String(id);
        option.textContent = `Vertex ${id}`;
        option.selected = id === lane;
        return option;
      }),
    );
  });

  function renderConflicts() {
    const destinations = laneSelects.map((select) => Number(select.value));
    const counts = new Map();
    destinations.forEach((destination) => counts.set(destination, (counts.get(destination) || 0) + 1));
    const hasConflict = [...counts.values()].some((count) => count > 1);
    const lanes = document.querySelector("#conflict-lane-visual");
    lanes.replaceChildren(
      ...destinations.map((destination, lane) => {
        const item = document.createElement("span");
        item.className = `lane-target${counts.get(destination) > 1 ? " has-conflict" : ""}`;
        item.setAttribute("aria-hidden", "true");
        item.append(
          document.createTextNode(`Lane ${lane} → `),
          Object.assign(document.createElement("strong"), { textContent: String(destination) }),
        );
        return item;
      }),
    );
    lanes.setAttribute(
      "aria-label",
      `Four vector lanes target vertices ${destinations.join(", ")}.`,
    );
    const conflictDestinations = [...counts]
      .filter(([, count]) => count > 1)
      .map(([destination]) => destination);
    document.querySelector("#conflict-status").textContent = hasConflict
      ? `Conflict: destination ${conflictDestinations.join(", ")} is targeted more than once. Use the safe atomic or scalar fallback.`
      : "Conflict-free block: all four destinations differ, so the vector lane update is safe.";
    document.querySelector("#conflict-status").classList.toggle("is-error", hasConflict);
  }

  laneSelects.forEach((select) => select.addEventListener("change", renderConflicts));
  renderConflicts();
  return () => {
    renderPacking();
    renderBits();
    renderConflicts();
  };
}

export function setupTeachingWidgets() {
  const redrawCsr = initializeCsrLab();
  const redrawLayer1 = initializeLayer1Lab();
  const redrawLayer2 = initializeLayer2Lab();
  return {
    redraw() {
      redrawCsr();
      redrawLayer1();
      redrawLayer2();
    },
  };
}
