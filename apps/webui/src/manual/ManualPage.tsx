// The manual as a page of its own, at /manual (served by the daemon as the same bundle): no daemon
// connection needed, so it opens even when HuygenSync is stopped. Where you are is in the address
// (/manual#in-depth/room), so Back and a bookmark work.
import { useEffect, useState } from "react";

import { Manual, type ManualAt } from "./Manual";
import { parseHash } from "./topics";

function fromHash(): ManualAt {
  return parseHash(location.hash) ?? { version: "everyday", id: "getting-started" };
}

export function ManualPage() {
  const [at, setAt] = useState<ManualAt>(fromHash);
  useEffect(() => {
    const back = () => setAt(fromHash());
    window.addEventListener("hashchange", back);
    return () => window.removeEventListener("hashchange", back);
  }, []);
  useEffect(() => {
    document.title = "HuygenSync manual";
  }, []);
  return (
    <main className="m-page">
      <Manual
        at={at}
        onNavigate={(next) => {
          history.pushState(null, "", `#${next.version}/${next.heading ?? next.id}`);
          setAt(next);
        }}
      />
    </main>
  );
}
