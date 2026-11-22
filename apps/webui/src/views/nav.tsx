// Which area is shown, for the screens that send you elsewhere ("Tune by ear" on Home, say).
import { createContext, useContext } from "react";

export const NavContext = createContext<(area: string) => void>(() => {});
export const useNav = () => useContext(NavContext);
