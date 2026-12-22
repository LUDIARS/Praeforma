/**
 * Element-shaped fakes for the browser live review library tests (no DOM library in this repo).
 * They implement only what the library reads: tagName, getAttribute, parentElement, children, childNodes,
 * style (getPropertyValue / getPropertyPriority / setProperty / removeProperty) and getBoundingClientRect.
 */

export interface FakeNode { nodeType: number; nodeValue?: string; parentElement: FakeElement | null }

export class FakeStyle {
  private values = new Map<string, { value: string; priority: string }>();
  constructor(initial: Record<string, string> = {}) {
    for (const [name, value] of Object.entries(initial)) this.values.set(name, { value, priority: '' });
  }
  getPropertyValue(name: string): string { return this.values.get(name)?.value ?? ''; }
  getPropertyPriority(name: string): string { return this.values.get(name)?.priority ?? ''; }
  setProperty(name: string, value: string, priority = ''): void { this.values.set(name, { value, priority }); }
  removeProperty(name: string): void { this.values.delete(name); }
  has(name: string): boolean { return this.values.has(name); }
}

export class FakeElement implements FakeNode {
  nodeType = 1;
  parentElement: FakeElement | null = null;
  childNodes: FakeNode[] = [];
  style: FakeStyle;
  box = { left: 0, top: 0, width: 100, height: 40 };
  constructor(public tagName: string, private attrs: Record<string, string> = {}, inlineStyle: Record<string, string> = {}) {
    this.style = new FakeStyle(inlineStyle);
  }
  get children(): FakeElement[] { return this.childNodes.filter((node): node is FakeElement => node.nodeType === 1); }
  getAttribute(name: string): string | null { return name in this.attrs ? this.attrs[name]! : null; }
  getBoundingClientRect() { return { ...this.box, x: this.box.left, y: this.box.top }; }
  append(...nodes: Array<FakeElement | string>): this {
    for (const node of nodes) {
      const child: FakeNode = typeof node === 'string' ? { nodeType: 3, nodeValue: node, parentElement: this } : node;
      child.parentElement = this;
      this.childNodes.push(child);
    }
    return this;
  }
}

export const el = (tag: string, attrs: Record<string, string> = {}, ...children: Array<FakeElement | string>) =>
  new FakeElement(tag.toUpperCase(), attrs).append(...children);

/** `<html><body>…children</body></html>` and returns body. */
export function page(...children: FakeElement[]): FakeElement {
  const body = el('body', {}, ...children);
  el('html', {}, body);
  return body;
}
