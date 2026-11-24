// A table whose heading and rows share one set of columns (one grid, each row a subgrid), so every
// figure sits under its heading whatever the screen width and whatever a row holds. Numbers are right-aligned in tabular figures; a sortable column sorts on a
// click. Below `narrowAt` pixels of its own width the table drops the columns marked optional, so a phone
// shows the name and the state and nothing is cut off. It is a real table to assistive technology.
import { useMemo, useState, type CSSProperties, type ReactNode } from "react";

export interface Column<T> {
  key: string;
  label: string;
  /** A CSS grid track: "minmax(0, 2fr)", "6em", "auto". */
  width: string;
  cell: (row: T) => ReactNode;
  numeric?: boolean;
  /** Hidden when the table is narrow. */
  optional?: boolean;
  /** Sorting by this column compares these values. */
  sortBy?: (row: T) => number | string;
}

export function DataTable<T>({
  label,
  columns,
  rows,
  rowKey,
  selected,
  onSelect,
  rowClass,
  initialSort,
  empty,
  ...rest
}: {
  label: string;
  columns: Column<T>[];
  rows: T[];
  rowKey: (row: T) => string;
  selected?: string | null;
  onSelect?: (key: string) => void;
  rowClass?: (row: T) => string | undefined;
  initialSort?: { key: string; descending?: boolean };
  empty?: ReactNode;
  "data-testid"?: string;
}) {
  const [sort, setSort] = useState(initialSort ?? null);
  const shown = useMemo(() => {
    const col = sort && columns.find((c) => c.key === sort.key);
    if (!col?.sortBy) return rows;
    const by = col.sortBy;
    const out = [...rows].sort((a, b) => {
      const x = by(a);
      const y = by(b);
      return x < y ? -1 : x > y ? 1 : 0;
    });
    return sort?.descending ? out.reverse() : out;
  }, [rows, columns, sort]);
  const template = columns.map((c) => c.width).join(" ");
  const narrow = columns
    .filter((c) => !c.optional)
    .map((c) => c.width)
    .join(" ");
  const style = {
    "--g-cols": template,
    "--g-cols-narrow": narrow,
  } as CSSProperties;
  return (
    <div className="g-dt-wrap">
      <div
        className="g-dt"
        role="table"
        aria-label={label}
        style={style}
        data-testid={rest["data-testid"]}
      >
        <div className="g-dt-row g-dt-head" role="row">
          {columns.map((c) => {
            const on = sort?.key === c.key;
            const cls = `g-dt-cell${c.numeric ? " g-dt-num" : ""}${c.optional ? " g-dt-opt" : ""}`;
            return (
              <div
                key={c.key}
                className={cls}
                role="columnheader"
                aria-sort={
                  on
                    ? sort?.descending
                      ? "descending"
                      : "ascending"
                    : undefined
                }
              >
                {c.sortBy ? (
                  <button
                    type="button"
                    className={`g-dt-sort${on ? " g-on" : ""}`}
                    onClick={() =>
                      setSort({
                        key: c.key,
                        descending: on ? !sort?.descending : Boolean(c.numeric),
                      })
                    }
                  >
                    {c.label}
                    <span aria-hidden="true">
                      {on ? (sort?.descending ? "↓" : "↑") : ""}
                    </span>
                  </button>
                ) : (
                  c.label
                )}
              </div>
            );
          })}
        </div>
        {shown.length === 0 && empty}
        {shown.map((row) => {
          const k = rowKey(row);
          const cells = columns.map((c) => (
            <div
              key={c.key}
              className={`g-dt-cell${c.numeric ? " g-dt-num" : ""}${c.optional ? " g-dt-opt" : ""}`}
              role="cell"
            >
              {c.cell(row)}
            </div>
          ));
          const cls = `g-dt-row${selected === k ? " g-sel" : ""}${rowClass ? ` ${rowClass(row) ?? ""}` : ""}`;
          return onSelect ? (
            <div
              key={k}
              className={`${cls} g-dt-pick`}
              role="row"
              tabIndex={0}
              aria-selected={selected === k}
              onClick={() => onSelect(k)}
              onKeyDown={(e) => {
                if (e.key === "Enter" || e.key === " ") {
                  e.preventDefault();
                  onSelect(k);
                }
              }}
              data-row={k}
            >
              {cells}
            </div>
          ) : (
            <div key={k} className={cls} role="row" data-row={k}>
              {cells}
            </div>
          );
        })}
      </div>
    </div>
  );
}
