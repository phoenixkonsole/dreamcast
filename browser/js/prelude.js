/*
 * The web's interfaces for the pages, what ns_js.c does not have.
 * (c) 2026 Pascal Papara, GPL v2 (as NetSurf)
 * D: the functions of ns_js.c, which no page gets to see.
 */
(function (d) {
'use strict';
var W = globalThis, doc = d.document, O = Object, AP = Array.prototype;
var def = (o, k, v) => O.defineProperty(o, k, { value: v, writable: true, configurable: true });
var getter = (o, k, g, s) => O.defineProperty(o, k, { get: g, set: s, configurable: true, enumerable: true });
var illegal = () => { throw new TypeError('Illegal constructor') };
var later = f => Promise.resolve().then(f);
var ON = Symbol(), WIN = {};

function mix(to, from) {
	for (var k of Reflect.ownKeys(from))
		if (k !== 'constructor') O.defineProperty(to, k, O.getOwnPropertyDescriptor(from, k));
	return to;
}
/* an interface with a prototype that exists */
function iface(name, proto, parent, make) {
	var C = make || function () { illegal() };
	O.defineProperty(C, 'name', { value: name, configurable: true });
	O.defineProperty(C, 'prototype', { value: proto, writable: false });
	def(proto, 'constructor', C);
	O.defineProperty(proto, Symbol.toStringTag, { value: name, configurable: true });
	if (parent) {
		O.setPrototypeOf(proto, parent.prototype);
		O.setPrototypeOf(C, parent);
	}
	def(W, name, C);
	return C;
}
function lib(name, C) { def(W, name, C); return C }

/* ---- events ---- */

class Event {
	constructor(type, o) {
		o = o || {};
		this.type = String(type);
		this.bubbles = !!o.bubbles;
		this.cancelable = !!o.cancelable;
		this.composed = !!o.composed;
		this.defaultPrevented = false;
		this.target = this.currentTarget = null;
		this.eventPhase = 0;
		this.timeStamp = performance.now();
		this.isTrusted = false;
	}
	preventDefault() { if (this.cancelable) this.defaultPrevented = true }
	stopPropagation() { this._stop = 1 }
	stopImmediatePropagation() { this._stop = 2 }
	composedPath() { return this._path ? this._path.slice() : [] }
	initEvent(t, b, c) { this.type = t; this.bubbles = !!b; this.cancelable = !!c }
	initCustomEvent(t, b, c, x) { this.initEvent(t, b, c); this.detail = x }
	get returnValue() { return !this.defaultPrevented }
	set returnValue(v) { if (!v) this.preventDefault() }
	get cancelBubble() { return !!this._stop }
	set cancelBubble(v) { if (v) this._stop = 1 }
	get srcElement() { return this.target }
}
lib('Event', Event);
for (let [i, n] of ['NONE', 'CAPTURING_PHASE', 'AT_TARGET', 'BUBBLING_PHASE'].entries()) def(Event, n, i), def(Event.prototype, n, i);
function eventClass(name, parent, fields) {
	var C = ({ [name]: class extends parent {
		constructor(t, o) {
			super(t, o);
			o = o || {};
			for (var k in fields) this[k] = o[k] !== undefined ? o[k] : fields[k];
		}
	} })[name];
	return lib(name, C);
}
var CustomEvent = eventClass('CustomEvent', Event, { detail: null });
var UIEvent = eventClass('UIEvent', Event, { view: null, detail: 0 });
var MouseEvent = eventClass('MouseEvent', UIEvent, { clientX: 0, clientY: 0, pageX: 0, pageY: 0, screenX: 0, screenY: 0,
	offsetX: 0, offsetY: 0, button: 0, buttons: 0, relatedTarget: null, ctrlKey: false, shiftKey: false, altKey: false, metaKey: false, which: 1 });
var PointerEvent = eventClass('PointerEvent', MouseEvent, { pointerId: 1, pointerType: 'mouse', isPrimary: true });
eventClass('WheelEvent', MouseEvent, { deltaX: 0, deltaY: 0, deltaMode: 0 });
var KeyboardEvent = eventClass('KeyboardEvent', UIEvent, { key: '', code: '', keyCode: 0, which: 0, charCode: 0, location: 0,
	repeat: false, ctrlKey: false, shiftKey: false, altKey: false, metaKey: false });
KeyboardEvent.prototype.getModifierState = () => false;
eventClass('FocusEvent', UIEvent, { relatedTarget: null });
eventClass('InputEvent', UIEvent, { data: null, inputType: '' });
eventClass('MessageEvent', Event, { data: null, origin: '', source: null, ports: [] });
eventClass('ProgressEvent', Event, { lengthComputable: false, loaded: 0, total: 0 });
eventClass('ErrorEvent', Event, { message: '', filename: '', lineno: 0, colno: 0, error: null });
eventClass('PopStateEvent', Event, { state: null });
eventClass('HashChangeEvent', Event, { oldURL: '', newURL: '' });
eventClass('StorageEvent', Event, { key: null, oldValue: null, newValue: null, url: '' });
eventClass('SubmitEvent', Event, { submitter: null });
eventClass('TransitionEvent', Event, { propertyName: '', elapsedTime: 0 });
eventClass('AnimationEvent', Event, { animationName: '', elapsedTime: 0 });
eventClass('PromiseRejectionEvent', Event, { promise: null, reason: null });

function report(e) {
	d.log('error: ' + e + (e && e.stack ? '\n' + e.stack : ''));
	if (report.busy) return;
	report.busy = true;
	try {
		var h = W.onerror;
		if (typeof h === 'function') h.call(W, String(e && e.message || e), location.href, 0, 0, e);
		dispatch(W, new ErrorEvent('error', { message: String(e), error: e, cancelable: true }), true);
	} catch (x) { }
	report.busy = false;
}

/* the listeners of an object: { type: [ {f, capture, once} ... ], on: { type: function } } */
var state = t => t[ON] || (def(t, ON, { l: O.create(null), on: O.create(null) }), t[ON]);
var self = t => t === undefined || t === null ? W : t;

class EventTarget {
	addEventListener(type, f, o) {
		if (!f) return;
		type = String(type);
		var capture = typeof o === 'object' && o ? !!o.capture : !!o, l = state(self(this)).l;
		l = l[type] || (l[type] = []);
		for (var x of l) if (x.f === f && x.capture === capture) return;
		var e = { f, capture, once: !!(o && o.once), passive: !!(o && o.passive) };
		l.push(e);
		if (o && o.signal) o.signal.addEventListener('abort', () => this.removeEventListener(type, f, capture));
		d.want(type);
		if ((type === 'load' || type === 'error') && this instanceof W.HTMLImageElement) d.picture(this, true);
	}
	removeEventListener(type, f, o) {
		var s = self(this)[ON], capture = typeof o === 'object' && o ? !!o.capture : !!o, l = s && s.l[type];
		if (!l) return;
		var i = l.findIndex(x => x.f === f && x.capture === capture);
		if (i >= 0) { l[i].gone = true; s.l[type] = l.filter((x, k) => k !== i) }
	}
	dispatchEvent(e) {
		if (!(e instanceof Event)) throw new TypeError('not an Event');
		return dispatch(self(this), e);
	}
}
lib('EventTarget', EventTarget);
O.defineProperty(EventTarget.prototype, Symbol.toStringTag, { value: 'EventTarget', configurable: true });

var compiled = new Map();
/* the function of an attribute as onclick="..." */
function inline(t, type) {
	if (!t.getAttribute) return null;
	var s = t.getAttribute('on' + type);
	if (s === null && t === doc.body && type === 'load') return null;
	if (!s) return null;
	var f = compiled.get(s);
	if (!f) {
		try { f = Function('event', 'with(document){with(this){' + s + '\n}}') } catch (e) { report(e); f = () => { } }
		if (compiled.size > 200) compiled.clear();
		compiled.set(s, f);
	}
	return f;
}
function call(t, e, phase) {
	var s = t[ON], type = e.type, l, f, r;
	e.currentTarget = t;
	e.eventPhase = phase;
	if (s && (l = s.l[type]))
		for (var x of l) {
			if (x.gone || (phase !== 2 && x.capture !== (phase === 1))) continue;
			if (x.once) t.removeEventListener(type, x.f, x.capture);
			try {
				if (typeof x.f === 'function') x.f.call(t, e);
				else if (typeof x.f.handleEvent === 'function') x.f.handleEvent(e);
			} catch (err) { report(err) }
			if (e._stop === 2) return;
		}
	if (phase !== 1) {
		f = s && type in s.on ? s.on[type] : inline(t, type);
		if (typeof f === 'function') {
			try {
				r = f.call(t, e);
				if (r === false) e.preventDefault();
			} catch (err) { report(err) }
		}
	}
}
function dispatch(t, e, quiet) {
	var path = [t], n = t, i;
	if (t.nodeType) {
		while ((n = n.parentNode)) path.push(n);
		if (path[path.length - 1] === doc && e.type !== 'load') path.push(W);
	}
	e.target = t;
	e._path = path;
	e._stop = 0;
	for (i = path.length - 1; i > 0 && !e._stop; i--) if (path[i][ON]) call(path[i], e, 1);
	if (!e._stop) call(t, e, 2);
	if (e.bubbles) for (i = 1; i < path.length && !e._stop; i++) call(path[i], e, 3);
	e.eventPhase = 0;
	e.currentTarget = null;
	if (!quiet && e.type === 'click' && !e.isTrusted && !e.defaultPrevented) activate(t);
	return !e.defaultPrevented;
}
/* what a click by a script does */
function activate(t) {
	var a = t.closest && t.closest('a[href],button,input,label'), h, f;
	if (!a) return;
	if (a.localName === 'a') {
		h = a.getAttribute('href');
		if (/^javascript:/i.test(h)) { try { (0, eval)(decodeURIComponent(h.slice(11))) } catch (e) { report(e) } }
		else location.assign(a.href);
	} else if (a.localName === 'label') {
		if ((f = a.control) && f !== t) f.click();
	} else if (a.type === 'checkbox') {
		a.checked = !a.checked;
		dispatch(a, new Event('change', { bubbles: true }));
	} else if (a.type === 'radio') {
		a.checked = true;
		dispatch(a, new Event('change', { bubbles: true }));
	} else if ((a.localName === 'button' && (a.getAttribute('type') || 'submit') === 'submit') || a.type === 'submit') {
		if (a.form) a.form.requestSubmit(a);
	}
}

function handlers(o, names) {
	for (let n of names.split(' '))
		getter(o, 'on' + n, function () { var s = self(this)[ON]; return s && s.on[n] || (this && inline(this, n)) || null },
			function (f) { state(self(this)).on[n] = typeof f === 'function' ? f : null; if (f) { d.want(n); if ((n === 'load' || n === 'error') && this instanceof W.HTMLImageElement) d.picture(this, true) } });
}
var COMMON = 'click dblclick mousedown mouseup mousemove mouseover mouseout mouseenter mouseleave wheel contextmenu keydown keyup keypress ' +
	'focus blur focusin focusout input change submit reset load error abort scroll resize touchstart touchmove touchend touchcancel ' +
	'pointerdown pointerup pointermove pointerover pointerout pointerenter pointerleave pointercancel dragstart drag dragend drop dragover ' +
	'select transitionend animationend toggle play pause ended timeupdate loadedmetadata loadeddata canplay progress volumechange playing waiting';

/* ---- lists and names ---- */

var NodeList = iface('NodeList', O.create(AP), null);
mix(NodeList.prototype, { item(i) { return this[i] || null } });
class HTMLCollection extends Object { }
iface('HTMLCollection', O.create(NodeList.prototype), null);
d.NodeList = NodeList.prototype;
mix(NodeList.prototype, { namedItem(n) { return this.find(e => e.id === n || e.getAttribute('name') === n) || null } });

class DOMTokenList {
	constructor(n) { def(this, '_n', n) }
	add() { for (var w of arguments) d.cls(this._n, 0, word(w)) }
	remove() { for (var w of arguments) d.cls(this._n, 1, word(w)) }
	toggle(w, f) { return d.cls(this._n, 2, word(w), f) }
	contains(w) { return d.cls(this._n, 3, w) }
	replace(a, b) { if (!this.contains(a)) return false; this.remove(a); this.add(b); return true }
	item(i) { return this._w()[i] || null }
	_w() { return (this._n.className.match(/\S+/g) || []).filter((x, i, a) => a.indexOf(x) === i) }
	get length() { return this._w().length }
	get value() { return this._n.className }
	set value(v) { this._n.className = v }
	toString() { return this._n.className }
	forEach(f, t) { this._w().forEach((w, i) => f.call(t, w, i, this)) }
	[Symbol.iterator]() { return this._w()[Symbol.iterator]() }
	keys() { return this._w().keys() }
	values() { return this._w().values() }
	entries() { return this._w().entries() }
}
function word(w) {
	w = String(w);
	if (w === '' || /\s/.test(w)) throw new DOMException(w === '' ? 'empty token' : 'white space in token', w === '' ? 'SyntaxError' : 'InvalidCharacterError');
	return w;
}
lib('DOMTokenList', DOMTokenList);

class DOMException extends Error {
	constructor(m, n) { super(m); def(this, 'name', n || 'Error'); def(this, 'code', ({ SyntaxError: 12, NotFoundError: 8, AbortError: 20, InvalidStateError: 11 })[n] || 0) }
}
lib('DOMException', DOMException);

/* ---- nodes ---- */

var Node = iface('Node', d.Node, EventTarget);
O.entries({ ELEMENT_NODE: 1, ATTRIBUTE_NODE: 2, TEXT_NODE: 3, CDATA_SECTION_NODE: 4, COMMENT_NODE: 8, DOCUMENT_NODE: 9, DOCUMENT_TYPE_NODE: 10,
	DOCUMENT_FRAGMENT_NODE: 11, DOCUMENT_POSITION_DISCONNECTED: 1, DOCUMENT_POSITION_PRECEDING: 2, DOCUMENT_POSITION_FOLLOWING: 4,
	DOCUMENT_POSITION_CONTAINS: 8, DOCUMENT_POSITION_CONTAINED_BY: 16 }).forEach(([k, v]) => { def(Node, k, v); def(Node.prototype, k, v) });
mix(d.Node, {
	get ownerDocument() { return this === doc ? null : doc },
	get baseURI() { return d.url('') },
	hasChildNodes() { return this.firstChild !== null },
	getRootNode() { var n = this, p; while ((p = n.parentNode)) n = p; return n },
	isSameNode(o) { return this === o },
	isEqualNode(o) { return !!o && this.nodeType === o.nodeType && (this._outer || this.nodeValue) === (o._outer || o.nodeValue) },
	lookupNamespaceURI() { return null }
});

var toNode = x => x instanceof Node ? x : doc.createTextNode(String(x));
function join(a) {
	if (a.length === 1) return toNode(a[0]);
	var f = doc.createDocumentFragment();
	for (var x of a) f.appendChild(toNode(x));
	return f;
}
var parentNode = {
	append() { this.appendChild(join(arguments)) },
	prepend() { this.insertBefore(join(arguments), this.firstChild) },
	replaceChildren() { while (this.firstChild) this.removeChild(this.firstChild); if (arguments.length) this.append.apply(this, arguments) }
};
var childNode = {
	before() { var p = this.parentNode; if (p) p.insertBefore(join(arguments), this) },
	after() { var p = this.parentNode; if (p) p.insertBefore(join(arguments), this.nextSibling) },
	replaceWith() { var p = this.parentNode; if (p) p.replaceChild(join(arguments), this) }
};

var CharacterData = iface('CharacterData', {
	get length() { return this.data.length },
	appendData(s) { this.data += s },
	substringData(i, n) { return this.data.substr(i, n) },
	deleteData(i, n) { this.replaceData(i, n, '') },
	insertData(i, s) { this.replaceData(i, 0, s) },
	replaceData(i, n, s) { var t = this.data; this.data = t.slice(0, i) + s + t.slice(i + n) }
}, Node);
mix(d.Text, childNode);
mix(d.Text, {
	splitText(i) { var t = doc.createTextNode(this.data.slice(i)); this.data = this.data.slice(0, i); if (this.parentNode) this.after(t); return t },
	get wholeText() { return this.data }
});
mix(d.Comment, childNode);
iface('Text', d.Text, CharacterData, function (s) { return doc.createTextNode(s === undefined ? '' : s) });
iface('Comment', d.Comment, CharacterData, function (s) { return doc.createComment(s === undefined ? '' : s) });
mix(d.DocumentFragment, parentNode);
mix(d.DocumentFragment, { getElementById(i) { return this.querySelector('#' + CSS.escape(i)) } });
iface('DocumentFragment', d.DocumentFragment, Node, function () { return doc.createDocumentFragment() });
iface('ShadowRoot', {}, DocumentFragment);

class DOMRect {
	constructor(x, y, w, h) { this.x = x || 0; this.y = y || 0; this.width = w || 0; this.height = h || 0 }
	get left() { return Math.min(this.x, this.x + this.width) }
	get top() { return Math.min(this.y, this.y + this.height) }
	get right() { return Math.max(this.x, this.x + this.width) }
	get bottom() { return Math.max(this.y, this.y + this.height) }
	toJSON() { return { x: this.x, y: this.y, width: this.width, height: this.height, top: this.top, right: this.right, bottom: this.bottom, left: this.left } }
}
lib('DOMRect', DOMRect);
lib('DOMRectReadOnly', DOMRect);

var CSSStyleDeclaration = iface('CSSStyleDeclaration', {
	getPropertyValue(n) { return this._c ? this._v(n) : d.style(this._n, String(n)) },
	setProperty(n, v, p) { d.style(this._n, String(n), v, p === 'important') },
	removeProperty(n) { var v = this.getPropertyValue(n); d.style(this._n, String(n), null); return v },
	getPropertyPriority() { return '' },
	item(i) { return O.keys(this)[i] || '' },
	get length() { return O.keys(this).length },
	cssText: ''
}, null);
var DOMStringMap = iface('DOMStringMap', {}, null);
var NODE = Symbol();

/* things of a node that are made when they are asked for */
var made = new WeakMap();
function of(n, k, f) {
	var m = made.get(n);
	if (!m) made.set(n, m = {});
	return m[k] || (m[k] = f(n));
}
function styleOf(n) {
	var p = O.create(CSSStyleDeclaration.prototype);
	def(p, '_n', n);
	return d.map(0, p, n);
}

class Attr {
	constructor(n, k) { this.ownerElement = n; this.name = this.nodeName = this.localName = k; this.specified = true }
	get value() { return this.ownerElement ? this.ownerElement.getAttribute(this.name) : this._v || '' }
	set value(v) { if (this.ownerElement) this.ownerElement.setAttribute(this.name, v); else this._v = v }
	get nodeValue() { return this.value }
	get nodeType() { return 2 }
}
lib('Attr', Attr);

mix(d.Element, parentNode);
mix(d.Element, childNode);
mix(d.Element, {
	get classList() { return of(this, 'c', n => new DOMTokenList(n)) },
	set classList(v) { this.className = v },
	get style() { return of(this, 's', styleOf) },
	set style(v) { this.setAttribute('style', v) },
	get dataset() { return of(this, 'd', n => d.map(1, DOMStringMap.prototype, n)) },
	get attributes() {
		var a = this.getAttributeNames().map(k => new Attr(this, k));
		O.setPrototypeOf(a, NamedNodeMap.prototype);
		return a;
	},
	getAttributeNode(k) { return this.hasAttribute(k) ? new Attr(this, k) : null },
	setAttributeNode(a) { this.setAttribute(a.name, a.value) },
	hasAttributes() { return this.getAttributeNames().length > 0 },
	getAttributeNS(n, k) { return this.getAttribute(k) },
	setAttributeNS(n, k, v) { this.setAttribute(k, v) },
	hasAttributeNS(n, k) { return this.hasAttribute(k) },
	removeAttributeNS(n, k) { this.removeAttribute(k) },
	getElementsByTagNameNS(n, k) { return this.getElementsByTagName(k) },
	toggleAttribute(k, f) {
		if (f === undefined) f = !this.hasAttribute(k);
		if (f) { if (!this.hasAttribute(k)) this.setAttribute(k, '') } else this.removeAttribute(k);
		return f;
	},
	get outerHTML() { return this._outer },
	set outerHTML(s) { var p = this.parentNode; if (p) { d.parse(s, p, this); p.removeChild(this) } },
	insertAdjacentHTML(w, s) { adjacent(this, w, (p, b) => d.parse(s, p, b)) },
	insertAdjacentElement(w, e) { adjacent(this, w, (p, b) => p.insertBefore(e, b)); return e },
	insertAdjacentText(w, s) { adjacent(this, w, (p, b) => p.insertBefore(doc.createTextNode(s), b)) },
	getBoundingClientRect() {
		var r = d.rect(this), v;
		if (!r) return new DOMRect();
		v = d.view();
		return new DOMRect(r[0] - v[0], r[1] - v[1], r[2], r[3]);
	},
	getClientRects() { var r = d.rect(this); return r ? [this.getBoundingClientRect()] : [] },
	get clientWidth() { return this === doc.documentElement ? d.view()[2] : inner(this, 2) },
	get clientHeight() { return this === doc.documentElement ? d.view()[3] : inner(this, 3) },
	get clientLeft() { return inner(this, 0) },
	get clientTop() { return inner(this, 1) },
	get scrollWidth() { return top(this) ? d.view()[4] : inner(this, 6) },
	get scrollHeight() { return top(this) ? d.view()[5] : inner(this, 7) },
	get scrollLeft() { return top(this) ? d.view()[0] : inner(this, 4) },
	get scrollTop() { return top(this) ? d.view()[1] : inner(this, 5) },
	set scrollLeft(x) { if (top(this)) d.scroll(x, d.view()[1]); else d.scroll(x, this.scrollTop, this) },
	set scrollTop(y) { if (top(this)) d.scroll(d.view()[0], y); else d.scroll(this.scrollLeft, y, this) },
	scrollTo(x, y) { if (typeof x === 'object') { y = x.top; x = x.left } this.scrollLeft = x || 0; this.scrollTop = y || 0 },
	scrollIntoView() { var r = d.rect(this); if (r) d.scroll(0, r[1]) },
	attachShadow() { throw new DOMException('no shadow trees', 'NotSupportedError') },
	get shadowRoot() { return null },
	get namespaceURI() { return 'http://www.w3.org/1999/xhtml' },
	get prefix() { return null },
	setPointerCapture() { }, releasePointerCapture() { }, hasPointerCapture() { return false },
	requestFullscreen() { return Promise.reject(new TypeError('no full screen')) },
	animate(k, o) {
		var a = { finished: Promise.resolve(), onfinish: null, cancel() { }, play() { }, pause() { }, finish() { }, addEventListener(t, f) { if (t === 'finish') later(f) } };
		later(() => a.onfinish && a.onfinish());
		var l = Array.isArray(k) && k[k.length - 1];
		if (l && (o && o.fill === 'forwards')) for (var p in l) this.style[p] = l[p];
		return a;
	},
	getAnimations() { return [] }
});
d.Element.scroll = d.Element.scrollTo;
def(d.Element, 'scrollBy', function (x, y) { if (typeof x === 'object') { y = x.top; x = x.left } this.scrollTo(this.scrollLeft + (x || 0), this.scrollTop + (y || 0)) });
var top = e => e === doc.documentElement || e === doc.body;
function inner(e, i) { var r = d.rect(e, 1); return r ? r[i] : 0 }
function adjacent(e, w, f) {
	w = String(w).toLowerCase();
	if (w === 'beforebegin') { if (e.parentNode) f(e.parentNode, e) }
	else if (w === 'afterbegin') f(e, e.firstChild);
	else if (w === 'beforeend') f(e, null);
	else if (w === 'afterend') { if (e.parentNode) f(e.parentNode, e.nextSibling) }
	else throw new DOMException(w, 'SyntaxError');
}
var Element = iface('Element', d.Element, Node);
iface('NamedNodeMap', O.create(AP), null);
mix(NamedNodeMap.prototype, {
	item(i) { return this[i] || null }, getNamedItem(n) { return this.find(a => a.name === n) || null },
	setNamedItem(a) { this[0] && this[0].ownerElement.setAttribute(a.name, a.value) }, removeNamedItem(n) { this[0] && this[0].ownerElement.removeAttribute(n) }
});

mix(d.HTMLElement, {
	get innerText() { return this.textContent },
	set innerText(s) {
		s = String(s);
		if (s.indexOf('\n') < 0) { this.textContent = s; return }
		this.textContent = '';
		s.split('\n').forEach((l, i) => { if (i) this.appendChild(doc.createElement('br')); if (l) this.appendChild(doc.createTextNode(l)) });
	},
	get outerText() { return this.textContent },
	get offsetWidth() { var r = d.rect(this); return r ? r[2] : 0 },
	get offsetHeight() { var r = d.rect(this); return r ? r[3] : 0 },
	get offsetLeft() { return offset(this, 0) },
	get offsetTop() { return offset(this, 1) },
	get offsetParent() {
		if (!d.rect(this) || this === doc.body) return null;
		for (var p = this.parentElement; p; p = p.parentElement) if (p === doc.body || d.computed(p, 'position') !== 'static') return p;
		return null;
	},
	click() { dispatch(this, new MouseEvent('click', { bubbles: true, cancelable: true, view: W })) },
	focus() {
		if (d.focus(this, true)) { fireFocus(this, 'focus'); fireFocus(this, 'focusin', true) }
	},
	blur() { if (d.focus(this, false)) fireFocus(this, 'blur') },
	get isContentEditable() { return false },
	get draggable() { return this.getAttribute('draggable') === 'true' },
	set draggable(v) { this.setAttribute('draggable', !!v) },
	get spellcheck() { return false }, set spellcheck(v) { }
});
function fireFocus(e, t, b) { dispatch(e, new FocusEvent(t, { bubbles: !!b })) }
function offset(e, i) {
	var r = d.rect(e), p = e.offsetParent, q;
	if (!r) return 0;
	if (p && p !== doc.body && (q = d.rect(p))) return r[i] - q[i] - d.rect(p, 1)[i];
	return r[i];
}
handlers(d.HTMLElement, COMMON);
handlers(d.HTMLElement, 'copy cut paste');
var HTMLElement = iface('HTMLElement', d.HTMLElement, Element, function () {
	/* the constructor of a custom element, see upgrade() */
	var e = upgrade.now, C = new.target;
	if (!C) illegal();
	if (!e) {
		var n = customs.names.get(C);
		if (!n) illegal();
		upgrade.off = true;
		try { e = doc.createElement(n) } finally { upgrade.off = false }
	}
	upgrade.now = null;
	O.setPrototypeOf(e, C.prototype);
	return e;
});

/* ---- the elements ---- */

var parts = { link: d.link, source: d.source, control: d.control, form: d.form, misc: d.misc };
var byTag = O.create(null);
function element(name, tags, kind, more) {
	var p = {};
	if (kind) mix(p, parts[kind]);
	if (more) mix(p, more);
	iface('HTML' + name + 'Element', p, HTMLElement);
	for (var t of tags.split(' ')) byTag[t] = p;
	return p;
}
/* the parts of an address, for links and location */
function urlParts(o, get, set) {
	for (let k of ['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'origin', 'username', 'password'])
		getter(o, k, function () { try { return new URL(get(this))[k] } catch (e) { return '' } },
			k === 'origin' ? undefined : function (v) { var u = new URL(get(this)); u[k] = v; set(this, u.href) });
}
var anchor = element('Anchor', 'a', 'link', {
	get text() { return this.textContent }, set text(s) { this.textContent = s },
	toString() { return this.href }, get relList() { return new DOMTokenList({ get className() { return '' } }) }
});
urlParts(anchor, e => e.href, (e, v) => { e.href = v });
element('Area', 'area', 'link');
element('Link', 'link', 'link', {
	get sheet() { return null },
	get relList() { var e = this; return { supports: () => false, contains: x => e.rel.split(' ').includes(x), add(x) { e.rel += ' ' + x } } }
});
element('Base', 'base', 'link');
var img = element('Image', 'img', 'source', {
	get complete() { return !this.getAttribute('src') || d.picture(this, true) !== null },
	get naturalWidth() { var p = d.picture(this); return p ? p[0] : 0 }, get naturalHeight() { var p = d.picture(this); return p ? p[1] : 0 },
	get currentSrc() { return this.src },
	decode() { return new Promise((y, n) => { var p = d.picture(this, true); if (p) y(); else if (p === false) n(new DOMException('no picture', 'EncodingError')); else { this.addEventListener('load', () => y(), { once: true }); this.addEventListener('error', () => n(new DOMException('no picture', 'EncodingError')), { once: true }) } }) },
	get width() { return +this.getAttribute('width') || this.offsetWidth || this.naturalWidth }, set width(v) { this.setAttribute('width', v) },
	get height() { return +this.getAttribute('height') || this.offsetHeight || this.naturalHeight }, set height(v) { this.setAttribute('height', v) }
});
var srcOf = O.getOwnPropertyDescriptor(img, 'src');
getter(img, 'src', srcOf.get, function (v) {
	srcOf.set.call(this, v);
	d.picture(this, true);
});
def(W, 'Image', function (w, h) { var e = doc.createElement('img'); if (w !== undefined) e.width = w; if (h !== undefined) e.height = h; return e });
W.Image.prototype = img;
element('Script', 'script', 'source', { get text() { return this.textContent }, set text(s) { this.textContent = s }, noModule: false });
W.HTMLScriptElement.supports = t => t === 'classic';
element('IFrame', 'iframe', 'source', {
	get contentWindow() { return null }, get contentDocument() { return null },
	get sandbox() { return new DOMTokenList(this) }, get allow() { return this.getAttribute('allow') || '' }, set allow(v) { this.setAttribute('allow', v) }
});
element('Embed', 'embed', 'source');
element('Source', 'source', 'source');
element('Track', 'track', 'source');
var media = {
	paused: true, ended: false, currentTime: 0, duration: NaN, volume: 1, muted: false, playbackRate: 1, readyState: 0, networkState: 0, error: null,
	play() {
		var u = this.currentSrc;
		if (!this.paused) return Promise.resolve();
		if (!u || /\.(webm|ogv|ogg|opus|m3u8|mpd|wav|flac)([?#]|$)/i.test(u) || u.startsWith('blob:')) return Promise.reject(new DOMException('no player for this', 'NotSupportedError'));
		if (!d.play(this, u)) return Promise.reject(new DOMException('only after a click', 'NotAllowedError'));
		this.paused = false; this.ended = false;
		later(() => { for (var e of ['play', 'playing']) dispatch(this, new Event(e)) });
		return Promise.resolve();
	},
	pause() { }, load() { }, canPlayType(t) { return /^(video|audio)\/(mp4|x-m4[av])/.test(t = String(t)) ? /codecs/.test(t) ? /av01|hev1|hvc1|vp0?9|opus|ac-3|ec-3/.test(t) ? '' : 'probably' : 'maybe' : /^audio\/(mp3|mpeg)/.test(t) ? 'probably' : '' },
	get buffered() { return { length: 0 } }, get seekable() { return { length: 0 } }, get played() { return { length: 0 } },
	get currentSrc() {
		if (this.src) return this.src;
		var l = AP.slice.call(this.querySelectorAll('source')), s = l.find(x => this.canPlayType(x.type) || !x.type && /\.(mp4|mp3|m4a)([?#]|$)/i.test(x.src)) || l[0];
		return s ? s.src : '';
	},
	requestPictureInPicture() { return Promise.reject(new DOMException('no', 'NotSupportedError')) },
	addTextTrack() { return {} }, get textTracks() { return [] }
};
var mediaElement = element('Media', '', 'source', media);
element('Video', 'video', 'source', media);
element('Audio', 'audio', 'source', media);
/* sounds play while the page goes on; from memory, so not long ones */
function soundLoad(a) {
	var u = a.currentSrc;
	if (!u) return Promise.reject(new DOMException('no source', 'NotSupportedError'));
	if (a._got && a._got.u === u) return a._got.p;
	def(a, '_got', { u, p: new Promise((yes, no) => {
		a.networkState = 2;
		var bad = () => { a.networkState = 3; a.error = { code: 4, message: 'no player for this' }; dispatch(a, new Event('error')); no(new DOMException('no player for this', 'NotSupportedError')) };
		try {
			d.request(u, null, [], (status, head, data) => {
				if (!(status >= 200 && status < 300) || !data.byteLength) return bad();
				a.networkState = 1; a.readyState = 4;
				yes(data);
				for (var e of ['loadedmetadata', 'loadeddata', 'canplay', 'canplaythrough']) dispatch(a, new Event(e));
			}, true);
		} catch (e) { bad() }
	}) });
	a._got.p.catch(() => { });
	return a._got.p;
}
function soundEnd(a, why) {
	if (a._id === undefined) return;
	d.sound_at(a._id, -1);
	W.clearInterval(a._poll);
	def(a, '_id', undefined);
	a.paused = true;
	dispatch(a, new Event('timeupdate'));
	dispatch(a, new Event('pause'));
	if (why) { a.ended = true; dispatch(a, new Event('ended')) }
}
mix(byTag.audio, {
	play() {
		if (!this.paused) return Promise.resolve();
		this.paused = false; this.ended = false;
		dispatch(this, new Event('play'));
		return soundLoad(this).then(data => {
			if (this.paused) throw new DOMException('paused', 'AbortError');
			var r = d.sound(data, this.muted ? 0 : this.volume, this.loop, this.ended ? 0 : this._at * 1000 | 0);
			if (!r) { this.paused = true; throw r === null ? new DOMException('only after a click', 'NotAllowedError') : new DOMException('no player for this', 'NotSupportedError') }
			def(this, '_id', r[0]);
			this.duration = r[1] / 1000;
			def(this, '_poll', W.setInterval(() => {
				var p = d.sound_at(this._id);
				if (p < 0) { def(this, '_at', 0); soundEnd(this, true) } else { def(this, '_at', p / 1000); dispatch(this, new Event('timeupdate')) }
			}, 250));
			dispatch(this, new Event('durationchange'));
			dispatch(this, new Event('playing'));
		}, e => { this.paused = true; throw e });
	},
	pause() { var p; if (this._id === undefined) { this.paused = true; return } p = d.sound_at(this._id); if (p >= 0) def(this, '_at', p / 1000); soundEnd(this) },
	load() { if (this.currentSrc) soundLoad(this) },
	canPlayType(t) { return /^audio\/(x-|vnd\.)?wav/.test(t = String(t)) ? 'maybe' : media.canPlayType.call(this, t) },
	get currentTime() { var p = this._id === undefined ? -1 : d.sound_at(this._id); return p >= 0 ? p / 1000 : this._at },
	set currentTime(v) { var on = this._id !== undefined; if (on) { d.sound_at(this._id, -1); def(this, '_id', undefined); W.clearInterval(this._poll); this.paused = true } def(this, '_at', Math.max(0, +v || 0)); if (on) this.play().catch(() => { }) },
	get volume() { return this._volume }, set volume(v) { def(this, '_volume', Math.min(1, Math.max(0, +v))); if (this._id !== undefined) d.sound_at(this._id, this.muted ? 0 : this._volume, this.loop) }
});
def(byTag.audio, '_volume', 1); def(byTag.audio, '_at', 0);
def(W, 'Audio', function (s) { var e = doc.createElement('audio'); if (s) e.src = s; return e });

var formOf = {
	get form() { var f = this.getAttribute('form'); return f ? doc.getElementById(f) : this.closest('form') },
	get labels() { var l = this.id ? AP.slice.call(doc.querySelectorAll('label[for="' + this.id + '"]')) : [], p = this.closest('label'); if (p && !l.includes(p)) l.push(p); return l },
	get willValidate() { return !this.disabled }, get validationMessage() { return this._bad || '' },
	get validity() {
		var v = this.value, t = this.type, r = { valueMissing: this.required && (t === 'checkbox' ? !this.checked : !v), customError: !!this._bad, typeMismatch: false, patternMismatch: false,
			tooLong: false, tooShort: false, rangeUnderflow: false, rangeOverflow: false, stepMismatch: false, badInput: false };
		if (v && t === 'email') r.typeMismatch = !/^[^\s@]+@[^\s@]+$/.test(v);
		if (v && this.pattern) try { r.patternMismatch = !new RegExp('^(?:' + this.pattern + ')$').test(v) } catch (e) { }
		r.valid = !O.values(r).includes(true);
		return r;
	},
	checkValidity() { return this.validity.valid || (dispatch(this, new Event('invalid', { cancelable: true })), false) },
	reportValidity() { return this.checkValidity() },
	setCustomValidity(s) { def(this, '_bad', s) },
	select() { this.focus() }, setSelectionRange() { },
	get selectionStart() { return this.value.length }, set selectionStart(v) { }, get selectionEnd() { return this.value.length }, set selectionEnd(v) { }
};
element('Input', 'input', 'control', formOf);
mix(byTag.input, {
	get type() { return (this.getAttribute('type') || 'text').toLowerCase() }, set type(v) { this.setAttribute('type', v) },
	get valueAsNumber() { return this.value === '' ? NaN : +this.value }, set valueAsNumber(v) { this.value = v },
	get defaultChecked() { return this.hasAttribute('checked') }, set defaultChecked(v) { this.toggleAttribute('checked', !!v) },
	get files() { return [] }, indeterminate: false, get list() { return null }
});
element('TextArea', 'textarea', 'control', formOf);
mix(byTag.textarea, { get type() { return 'textarea' }, get textLength() { return this.value.length } });
element('Button', 'button', 'control', formOf);
mix(byTag.button, {
	get value() { return this.getAttribute('value') || '' }, set value(v) { this.setAttribute('value', v) },
	get type() { return this.getAttribute('type') || 'submit' }, set type(v) { this.setAttribute('type', v) }
});
element('Select', 'select', 'control', formOf);
mix(byTag.select, {
	get type() { return this.multiple ? 'select-multiple' : 'select-one' },
	get options() { var l = this.querySelectorAll('option'), s = this; def(l, 'add', (o, b) => s.add(o, b)); def(l, 'remove', i => s.remove(i)); getter(l, 'selectedIndex', () => s.selectedIndex); return l },
	get selectedOptions() { return this.querySelectorAll('option').filter(o => o.selected) },
	get selectedIndex() { var l = this.querySelectorAll('option'), i = l.findIndex(o => o.selected); return i < 0 && l.length && !this.multiple ? 0 : i },
	set selectedIndex(i) { this.querySelectorAll('option').forEach((o, k) => { o.selected = k === i }) },
	get length() { return this.querySelectorAll('option').length },
	item(i) { return this.querySelectorAll('option')[i] || null },
	add(o, b) { if (typeof b === 'number') b = this.options[b]; this.insertBefore(o, b || null) },
	remove(i) { if (i === undefined) childRemove.call(this); else { var o = this.options[i]; if (o) childRemove.call(o) } }
});
var childRemove = d.Element.remove;
element('Option', 'option', 'control', {
	get text() { return this.textContent.trim().replace(/\s+/g, ' ') }, set text(s) { this.textContent = s },
	get index() { var s = this.closest('select'); return s ? s.querySelectorAll('option').indexOf(this) : 0 },
	get form() { return this.closest('form') }, get defaultSelected() { return this.hasAttribute('selected') }
});
def(W, 'Option', function (t, v, a, s) { var o = doc.createElement('option'); if (t !== undefined) o.textContent = t; if (v !== undefined) o.value = v; if (s) o.selected = true; return o });
element('OptGroup', 'optgroup', 'control');
element('FieldSet', 'fieldset', 'control', formOf);
element('Label', 'label', 'misc', {
	get control() { return this.htmlFor ? doc.getElementById(this.htmlFor) : this.querySelector('input,select,textarea,button') }, get form() { return this.closest('form') }
});
element('Output', 'output', 'misc', { get value() { return this.textContent }, set value(v) { this.textContent = v } });
element('Form', 'form', 'form', {
	get elements() {
		var l = doc.querySelectorAll('input,select,textarea,button,fieldset,output').filter(e => e.form === this);
		O.setPrototypeOf(l, NodeList.prototype);
		for (var e of l) { var n = e.getAttribute('name') || e.id; if (n && !(n in l)) def(l, n, e) }
		return l;
	},
	get length() { return this.elements.length },
	submit() { d.submit(this) },
	requestSubmit(b) { if (dispatch(this, new SubmitEvent('submit', { bubbles: true, cancelable: true, submitter: b || null }))) d.submit(this) },
	reset() {
		if (!dispatch(this, new Event('reset', { bubbles: true, cancelable: true }))) return;
		for (var e of this.elements) if (e.type === 'checkbox' || e.type === 'radio') e.checked = e.hasAttribute('checked'); else if (e.localName !== 'button') e.value = e.getAttribute('value') || '';
	},
	checkValidity() { return this.elements.every(e => !e.checkValidity || e.checkValidity()) },
	reportValidity() { return this.checkValidity() }, get noValidate() { return this.hasAttribute('novalidate') }, set noValidate(v) { this.toggleAttribute('novalidate', !!v) }
});
function sized(e, k, v) {
	var c = e._x;
	v = v > 0 ? v | 0 : 0;
	if (e.getAttribute(k) !== String(v)) e.setAttribute(k, v);
	if (c) d.reset(c);
}
element('Canvas', 'canvas', null, {
	get width() { return this.hasAttribute('width') ? +this.getAttribute('width') | 0 : 300 }, set width(v) { sized(this, 'width', v) },
	get height() { return this.hasAttribute('height') ? +this.getAttribute('height') | 0 : 150 }, set height(v) { sized(this, 'height', v) },
	getContext(k) {
		if (k !== '2d') return null;
		if (!this._x) { def(this, '_x', d.context(this)); if (this._x) def(this._x, 'canvas', this) }
		return this._x;
	},
	toDataURL() { return 'data:,' }, toBlob(f) { later(() => f(null)) },
	transferToImageBitmap() { return bitmapOf(this) }, transferControlToOffscreen() { return this }
});
class ImageData {
	constructor(a, w, h) {
		if (typeof a === 'number') { h = w; w = a; a = new Uint8ClampedArray(w * h * 4) } else if (h === undefined) h = a.length / 4 / w;
		def(this, 'data', a); def(this, 'width', w); def(this, 'height', h); def(this, 'colorSpace', 'srgb');
	}
}
lib('ImageData', ImageData);
mix(d.Context2D, {
	direction: 'ltr', filter: 'none', shadowBlur: 0, shadowColor: 'rgba(0, 0, 0, 0)', shadowOffsetX: 0, shadowOffsetY: 0, imageSmoothingQuality: 'low',
	fontKerning: 'auto', letterSpacing: '0px',
	getImageData(x, y, w, h) { x = +x; y = +y; if (w < 0) { x += w; w = -w } if (h < 0) { y += h; h = -h } w = w | 0; h = h | 0; return new ImageData(d.pixels(this, x, y, w, h), w, h) },
	putImageData(i, x, y, a = 0, b = 0, w = i.width, h = i.height) { d.put(this, i.data, i.width, i.height, x, y, a, b, w, h) },
	createImageData(w, h) { return typeof w === 'object' ? new ImageData(w.width, w.height) : new ImageData(Math.abs(w) | 0, Math.abs(h) | 0) },
	measureText(t) {
		var w = d.measure(this, String(t)), p = this._px, a = this.textAlign, l = a === 'center' ? w / 2 : a === 'right' || a === 'end' ? w : 0;
		return { width: w, actualBoundingBoxLeft: l, actualBoundingBoxRight: w - l, actualBoundingBoxAscent: p * .73, actualBoundingBoxDescent: p * .2,
			fontBoundingBoxAscent: p * .9, fontBoundingBoxDescent: p * .21, emHeightAscent: p * .8, emHeightDescent: p * .2, alphabeticBaseline: 0, hangingBaseline: p * .73 };
	},
	getTransform() { return new DOMMatrix([this._a, this._b, this._c, this._d, this._e, this._f]) },
	getContextAttributes() { return { alpha: true, desynchronized: false, colorSpace: 'srgb', willReadFrequently: false } },
	isContextLost() { return false }, drawFocusIfNeeded() { }
});
for (let k of ['_a', '_b', '_c', '_d', '_e', '_f', '_px']) O.defineProperty(d.Context2D, k, { enumerable: false });
iface('CanvasRenderingContext2D', d.Context2D);
iface('CanvasGradient', d.Gradient);
def(W, 'CanvasPattern', W.CanvasGradient);
class DOMMatrix {
	constructor(m) {
		m = typeof m === 'string' ? (m.match(/-?[\d.]+(?:e-?\d+)?/g) || [1, 0, 0, 1, 0, 0]).map(Number) : m || [1, 0, 0, 1, 0, 0];
		if (m.length === 16) m = [m[0], m[1], m[4], m[5], m[12], m[13]];
		this.a = m[0]; this.b = m[1]; this.c = m[2]; this.d = m[3]; this.e = m[4]; this.f = m[5];
	}
	multiplySelf(n) { var m = this.multiply(n); return O.assign(this, m) }
	multiply(n) { return new DOMMatrix([this.a * n.a + this.c * n.b, this.b * n.a + this.d * n.b, this.a * n.c + this.c * n.d, this.b * n.c + this.d * n.d, this.a * n.e + this.c * n.f + this.e, this.b * n.e + this.d * n.f + this.f]) }
	translate(x = 0, y = 0) { return this.multiply(new DOMMatrix([1, 0, 0, 1, x, y])) } translateSelf(x, y) { return O.assign(this, this.translate(x, y)) }
	scale(x = 1, y = x) { return this.multiply(new DOMMatrix([x, 0, 0, y, 0, 0])) } scaleSelf(x, y) { return O.assign(this, this.scale(x, y)) }
	rotate(g = 0) { g *= Math.PI / 180; return this.multiply(new DOMMatrix([Math.cos(g), Math.sin(g), -Math.sin(g), Math.cos(g), 0, 0])) } rotateSelf(g) { return O.assign(this, this.rotate(g)) }
	inverse() { var t = this, q = t.a * t.d - t.b * t.c; return new DOMMatrix([t.d / q, -t.b / q, -t.c / q, t.a / q, (t.c * t.f - t.d * t.e) / q, (t.b * t.e - t.a * t.f) / q]) } invertSelf() { return O.assign(this, this.inverse()) }
	transformPoint(p) { return { x: this.a * p.x + this.c * p.y + this.e, y: this.b * p.x + this.d * p.y + this.f, z: 0, w: 1 } }
	get isIdentity() { return this.a === 1 && this.d === 1 && !this.b && !this.c && !this.e && !this.f } get is2D() { return true }
	get m11() { return this.a } get m12() { return this.b } get m21() { return this.c } get m22() { return this.d } get m41() { return this.e } get m42() { return this.f }
	toString() { return 'matrix(' + [this.a, this.b, this.c, this.d, this.e, this.f].join(', ') + ')' }
}
if (!W.DOMMatrix) for (let k of ['DOMMatrix', 'DOMMatrixReadOnly', 'WebKitCSSMatrix']) def(W, k, DOMMatrix);
/* the data of an SVG path */
function svgPath(p, s) {
	var x = 0, y = 0, X = 0, Y = 0, cx = 0, cy = 0, last = '', m;
	var re = /([a-zA-Z])([^a-zA-Z]*(?:e[-+]?\d+[^a-zA-Z]*)*)/g, size = { M: 2, L: 2, H: 1, V: 1, C: 6, S: 4, Q: 4, T: 2, A: 7, Z: 0 };
	while (m = re.exec(s)) {
		var c = m[1], C = c.toUpperCase(), rel = c !== C, n = size[C], a = [], q, g = C === 'A' ? /[-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi : null;
		if (n === undefined) return;
		if (g) {        /* flags may stand without a space */
			for (var t = m[2], i = 0; t = t.replace(/^[\s,]+/, '');) { q = i % 7 === 3 || i % 7 === 4 ? t[0] : (t.match(/^[-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/i) || [''])[0]; if (!q) break; a.push(+q); t = t.slice(q.length); i++ }
		} else a = (m[2].match(/[-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi) || []).map(Number);
		for (i = 0; i === 0 || i + n <= a.length; i += n || 1) {
			if (n && i + n > a.length || !n && i) break;
			var v = a.slice(i, i + n), ox = rel ? x : 0, oy = rel ? y : 0;
			if (C === 'Z') { p.closePath(); x = X; y = Y }
			else if (C === 'H') p.lineTo(x = v[0] + ox, y);
			else if (C === 'V') p.lineTo(x, y = v[0] + oy);
			else if (C === 'A') { svgArc(p, x, y, v[0], v[1], v[2] * Math.PI / 180, v[3], v[4], v[5] + ox, v[6] + oy); x = v[5] + ox; y = v[6] + oy }
			else {
				for (var j = 0; j < n; j += 2) { v[j] += ox; v[j + 1] += oy }
				if (C === 'M') { if (i) p.lineTo(v[0], v[1]); else { p.moveTo(v[0], v[1]); X = v[0]; Y = v[1] } }
				else if (C === 'L') p.lineTo(v[0], v[1]);
				else if (C === 'C') { p.bezierCurveTo(...v); cx = v[2]; cy = v[3] }
				else if (C === 'S') { p.bezierCurveTo(/[CS]/.test(last) ? 2 * x - cx : x, /[CS]/.test(last) ? 2 * y - cy : y, ...v); cx = v[0]; cy = v[1] }
				else if (C === 'Q') { p.quadraticCurveTo(...v); cx = v[0]; cy = v[1] }
				else if (C === 'T') { cx = /[QT]/.test(last) ? 2 * x - cx : x; cy = /[QT]/.test(last) ? 2 * y - cy : y; p.quadraticCurveTo(cx, cy, v[0], v[1]) }
				x = v[n - 2]; y = v[n - 1];
			}
			last = C;
		}
	}
}
function svgArc(p, x0, y0, rx, ry, f, large, sweep, x, y) {
	rx = Math.abs(rx); ry = Math.abs(ry);
	if (!rx || !ry) return p.lineTo(x, y);
	if (x0 === x && y0 === y) return;
	var c = Math.cos(f), s = Math.sin(f), a = (x0 - x) / 2, b = (y0 - y) / 2, u = c * a + s * b, v = c * b - s * a, l = u * u / rx / rx + v * v / ry / ry;
	if (l > 1) { rx *= Math.sqrt(l); ry *= Math.sqrt(l) }
	var k = Math.sqrt(Math.max(0, (rx * rx * ry * ry - rx * rx * v * v - ry * ry * u * u) / (rx * rx * v * v + ry * ry * u * u))) * (!large === !sweep ? -1 : 1);
	var h = k * rx * v / ry, i = -k * ry * u / rx, from = Math.atan2((v - i) / ry, (u - h) / rx), to = Math.atan2((-v - i) / ry, (-u - h) / rx);
	p.ellipse(c * h - s * i + (x0 + x) / 2, s * h + c * i + (y0 + y) / 2, rx, ry, f, from, to, !sweep);
}
iface('Path2D', d.Path2D, null, function Path2D(p) { var q = d.path(p); if (typeof p === 'string') svgPath(q, p); return q });
def(W, 'OffscreenCanvas', function OffscreenCanvas(w, h) { var c = doc.createElement('canvas'); c.width = w; c.height = h; def(c, 'convertToBlob', () => Promise.resolve(new Blob([]))); return c });
function bitmapOf(s, x = 0, y = 0, w, h) {
	var c = doc.createElement('canvas');
	if (s instanceof ImageData) { c.width = s.width; c.height = s.height; c.getContext('2d').putImageData(s, 0, 0) } else {
		c.width = w || s.naturalWidth || s.width; c.height = h || s.naturalHeight || s.height;
		c.getContext('2d').drawImage(s, -x, -y);
	}
	def(c, 'close', () => { c.width = c.height = 0 });
	return c;
}
def(W, 'ImageBitmap', class ImageBitmap { });
def(W, 'createImageBitmap', (s, x, y, w, h) => {
	if (typeof x !== 'number') x = y = w = h = undefined;
	if (!(s instanceof Blob)) return Promise.resolve().then(() => bitmapOf(s, x, y, w, h));
	return new Promise((g, n) => { var i = new Image(), u = URL.createObjectURL(s); i.onload = () => g(bitmapOf(i, x, y, w, h)); i.onerror = () => n(new DOMException('no picture', 'InvalidStateError')); i.src = u });
});
element('Template', 'template', null, {
	get content() {
		var f = doc.createDocumentFragment();
		while (this.firstChild) f.appendChild(this.firstChild);
		return of(this, 't', () => f);
	}
});
var table = {
	get rows() { return this.querySelectorAll('tr') }, get tBodies() { return this.querySelectorAll('tbody') },
	get tHead() { return this.querySelector('thead') }, get caption() { return this.querySelector('caption') },
	insertRow(i) { var r = doc.createElement('tr'), l = this.rows, b = this.localName === 'table' ? this.tBodies[0] || this.appendChild(doc.createElement('tbody')) : this; if (i === undefined || i < 0 || i >= l.length) b.appendChild(r); else l[i].before(r); return r },
	deleteRow(i) { var l = this.rows, r = l[i < 0 ? l.length - 1 : i]; if (r) r.remove() }
};
element('Table', 'table', 'misc', table);
element('TableSection', 'tbody thead tfoot', 'misc', table);
element('TableRow', 'tr', 'misc', {
	get cells() { return this.children }, get rowIndex() { var t = this.closest('table'); return t ? t.rows.indexOf(this) : -1 },
	get sectionRowIndex() { return this.parentNode ? this.parentNode.children.indexOf(this) : -1 },
	insertCell(i) { var c = doc.createElement('td'); this.insertBefore(c, i === undefined || i < 0 ? null : this.children[i] || null); return c },
	deleteCell(i) { var c = this.children[i]; if (c) c.remove() }
});
element('TableCell', 'td th', 'misc', { get cellIndex() { return this.parentNode ? this.parentNode.children.indexOf(this) : -1 } });
element('Style', 'style', 'misc', { get sheet() { return of(this, 'S', n => new CSSStyleSheet(n)) } });
for (let [n, t] of [['Body', 'body'], ['Head', 'head'], ['Html', 'html'], ['Title', 'title'], ['Meta', 'meta'], ['Div', 'div'], ['Span', 'span'],
	['Paragraph', 'p'], ['Heading', 'h1 h2 h3 h4 h5 h6'], ['UList', 'ul'], ['OList', 'ol'], ['LI', 'li'], ['DList', 'dl'], ['BR', 'br'], ['HR', 'hr'],
	['Pre', 'pre'], ['Quote', 'blockquote q'], ['Details', 'details'], ['Dialog', 'dialog'], ['Object', 'object'], ['Param', 'param'], ['Map', 'map'],
	['Legend', 'legend'], ['Progress', 'progress'], ['Meter', 'meter'], ['TableCol', 'col colgroup'], ['TableCaption', 'caption'], ['Mod', 'ins del'],
	['Time', 'time'], ['Data', 'data'], ['Slot', 'slot'], ['Picture', 'picture'], ['DataList', 'datalist'], ['Frame', 'frame'], ['FrameSet', 'frameset'], ['Unknown', '']])
	element(n, t, n === 'Div' || n === 'Span' || n === 'Paragraph' ? null : 'misc');
getter(byTag.title, 'text', function () { return this.textContent }, function (s) { this.textContent = s });
mix(byTag.dialog, {
	show() { this.setAttribute('open', '') }, showModal() { this.setAttribute('open', '') },
	close(v) { this.removeAttribute('open'); if (v !== undefined) this.returnValue = v; dispatch(this, new Event('close')) }
});
iface('SVGElement', {}, Element);

/* ---- custom elements ---- */

var customs = { map: new Map(), names: new Map(), wait: new Map() };
function upgrade(e, C) {
	if (O.getPrototypeOf(e) === C.prototype) return;
	upgrade.now = e;
	try { new C() } catch (x) { report(x) }
	upgrade.now = null;
	var a = C.observedAttributes;
	if (a && e.attributeChangedCallback) for (var n of a) if (e.hasAttribute(n)) try { e.attributeChangedCallback(n, null, e.getAttribute(n)) } catch (x) { report(x) }
}
function connect(e) { if (e.isConnected && e.connectedCallback && !made.get(e)?.on) { of(e, 'on', () => true); try { e.connectedCallback() } catch (x) { report(x) } } }
function customsIn(n) {
	if (!customs.map.size) return;
	for (var [k, C] of customs.map) for (var e of n.querySelectorAll(k)) { upgrade(e, C); connect(e) }
}
def(W, 'customElements', {
	define(n, C) {
		if (customs.map.has(n)) throw new DOMException(n + ' is defined', 'NotSupportedError');
		customs.map.set(n, C);
		customs.names.set(C, n);
		if (customs.map.size === 1) watchCustoms();
		for (var e of doc.querySelectorAll(n)) { upgrade(e, C); connect(e) }
		var w = customs.wait.get(n);
		if (w) w.r(C);
	},
	get(n) { return customs.map.get(n) },
	whenDefined(n) {
		if (customs.map.has(n)) return Promise.resolve(customs.map.get(n));
		var w = customs.wait.get(n);
		if (!w) { w = {}; w.p = new Promise(r => { w.r = r }); customs.wait.set(n, w) }
		return w.p;
	},
	upgrade(n) { customsIn(n) }
});
/* only pages with custom elements pay for this */
function watchCustoms() {
	var p = d.Node, add = p.appendChild, ins = p.insertBefore, seen = n => { if (n.isConnected) { var C = n.localName && customs.map.get(n.localName); if (C) { upgrade(n, C); connect(n) } if (n.querySelectorAll) customsIn(n) } };
	def(p, 'appendChild', function (n) { var l = n.nodeType === 11 ? n.childNodes : [n], r = add.call(this, n); l.forEach(seen); return r });
	def(p, 'insertBefore', function (n, b) { var l = n.nodeType === 11 ? n.childNodes : [n], r = ins.call(this, n, b); l.forEach(seen); return r });
	var h = O.getOwnPropertyDescriptor(d.Element, 'innerHTML');
	getter(d.Element, 'innerHTML', h.get, function (s) { h.set.call(this, s); if (this.isConnected) customsIn(this) });
	var set = d.Element.setAttribute, rem = d.Element.removeAttribute;
	var tell = (e, n, o, v) => { var C = customs.map.get(e.localName), a = C && C.observedAttributes; if (a && a.includes(n) && e.attributeChangedCallback) e.attributeChangedCallback(n, o, v) };
	def(d.Element, 'setAttribute', function (n, v) { var o = this.getAttribute(n); set.call(this, n, v); tell(this, n, o, String(v)) });
	def(d.Element, 'removeAttribute', function (n) { var o = this.getAttribute(n); rem.call(this, n); if (o !== null) tell(this, n, o, null) });
}
d.protoFor = n => {
	n = n.toLowerCase();
	if (n.indexOf('-') > 0) return HTMLElement.prototype;
	return byTag[n] || (/^(section|article|nav|header|footer|main|aside|b|i|u|s|em|strong|small|code|figure|figcaption|address|abbr|sub|sup|summary|noscript|center|font|dt|dd|var|kbd|samp|mark|cite|dfn|big|tt|strike|bdi|bdo|wbr|ruby|rt|rp)$/.test(n)
		? HTMLElement.prototype : W.HTMLUnknownElement.prototype);
};

/* ---- the document ---- */

mix(d.Document, parentNode);
var ready = 'loading', script = null;
mix(d.Document, {
	get readyState() { return ready },
	get defaultView() { return W },
	get title() { var t = this.querySelector('title'); return t ? t.textContent.trim().replace(/\s+/g, ' ') : '' },
	set title(s) { var t = this.querySelector('title'); if (!t) { t = this.createElement('title'); if (this.head) this.head.appendChild(t) } t.textContent = s },
	get URL() { return location.href }, get documentURI() { return location.href },
	get domain() { return location.hostname }, set domain(v) { },
	get referrer() { return '' },
	get location() { return location }, set location(v) { location.assign(v) },
	get compatMode() { return 'CSS1Compat' }, get characterSet() { return 'UTF-8' }, get charset() { return 'UTF-8' }, get contentType() { return 'text/html' },
	get hidden() { return false }, get visibilityState() { return 'visible' }, hasFocus() { return true },
	get forms() { return this.getElementsByTagName('form') }, get images() { return this.getElementsByTagName('img') },
	get links() { return this.querySelectorAll('a[href],area[href]') }, get scripts() { return this.getElementsByTagName('script') },
	get all() { return this.getElementsByTagName('*') }, get anchors() { return this.querySelectorAll('a[name]') },
	get embeds() { return this.getElementsByTagName('embed') }, get styleSheets() { return this.querySelectorAll('style').map(s => s.sheet) },
	get scrollingElement() { return this.documentElement },
	get doctype() { return { name: 'html', publicId: '', systemId: '', nodeType: 10 } },
	get fullscreenElement() { return null }, get fullscreenEnabled() { return false }, get pictureInPictureEnabled() { return false },
	get fonts() { return { ready: Promise.resolve(), load: () => Promise.resolve([]), check: () => true, addEventListener() { }, status: 'loaded', forEach() { }, add() { } } },
	get implementation() { return { createHTMLDocument: t => new DOMParser().parseFromString('<title>' + (t || '') + '</title>'), hasFeature: () => true } },
	createElementNS(n, t) { return this.createElement(t) },
	createEvent(t) { var C = { mouseevents: MouseEvent, mouseevent: MouseEvent, customevent: CustomEvent, keyboardevent: KeyboardEvent, uievents: UIEvent }[String(t).toLowerCase()] || Event; return new C('') },
	createAttribute(n) { return new Attr(null, n) },
	createRange() { return new Range() },
	createTreeWalker(r, w, f) { return walker(r, w, f) }, createNodeIterator(r, w, f) { return walker(r, w, f, true) },
	getSelection() { return W.getSelection() },
	importNode(n, x) { return n.cloneNode(x) }, adoptNode(n) { n.remove(); return n },
	elementFromPoint(x, y) { return d.at(x, y) }, elementsFromPoint(x, y) { var l = [], e = d.at(x, y); for (; e; e = e.parentElement) l.push(e); return l },
	open() { return this }, close() { }, execCommand() { return false }, queryCommandSupported() { return false }, exitFullscreen() { return Promise.resolve() },
	getElementsByTagNameNS(n, k) { return this.getElementsByTagName(k) }
});
handlers(d.Document, COMMON);
handlers(d.Document, 'readystatechange visibilitychange DOMContentLoaded selectionchange');
var create = d.Document.createElement;
def(d.Document, 'createElement', function (n) {
	var e = create.call(this, n), C;
	if (customs.map.size && !upgrade.off && (C = customs.map.get(e.localName))) upgrade(e, C);
	return e;
});
iface('Document', d.Document, Node);
def(W, 'HTMLDocument', W.Document);
def(W, 'document', doc);

function walker(root, what, filter, itself) {
	what = what === undefined || what === null ? -1 : what;
	var ok = n => {
		if (!(what & (1 << (n.nodeType - 1)))) return 3;
		if (!filter) return 1;
		return typeof filter === 'function' ? filter(n) : filter.acceptNode(n);
	};
	var w = {
		root, whatToShow: what, filter, currentNode: root, referenceNode: root,
		nextNode() {
			var n = w.currentNode, r = 1;
			if (itself && !w.begun) { w.begun = true; if (ok(n) === 1) return n }
			for (;;) {
				if (n.firstChild && r !== 2) n = n.firstChild;
				else { while (n !== root && !n.nextSibling) n = n.parentNode; if (n === root) return null; n = n.nextSibling }
				r = ok(n);
				if (r === 1) return w.currentNode = w.referenceNode = n;
			}
		},
		previousNode() {
			var n = w.currentNode;
			while (n !== root) {
				if (n.previousSibling) { n = n.previousSibling; while (n.lastChild) n = n.lastChild } else n = n.parentNode;
				if (ok(n) === 1) return w.currentNode = n;
			}
			return null;
		},
		parentNode() { var n = w.currentNode; while (n !== root && (n = n.parentNode)) if (ok(n) === 1) return w.currentNode = n; return null },
		firstChild() { for (var n = w.currentNode.firstChild; n; n = n.nextSibling) if (ok(n) === 1) return w.currentNode = n; return null },
		nextSibling() { for (var n = w.currentNode.nextSibling; n; n = n.nextSibling) if (ok(n) === 1) return w.currentNode = n; return null },
		detach() { }
	};
	return w;
}
def(W, 'NodeFilter', { SHOW_ALL: 0xFFFFFFFF, SHOW_ELEMENT: 1, SHOW_TEXT: 4, SHOW_COMMENT: 128, FILTER_ACCEPT: 1, FILTER_REJECT: 2, FILTER_SKIP: 3 });

class Range {
	constructor() { this.setStart(doc, 0); this.setEnd(doc, 0) }
	setStart(n, i) { this.startContainer = n; this.startOffset = i; this.commonAncestorContainer = n }
	setEnd(n, i) { this.endContainer = n; this.endOffset = i }
	setStartBefore(n) { this.setStart(n.parentNode, 0) } setEndAfter(n) { this.setEnd(n.parentNode, 0) }
	selectNode(n) { this.setStart(n.parentNode, 0); this._n = n } selectNodeContents(n) { this.setStart(n, 0); this.setEnd(n, n.childNodes.length) }
	get collapsed() { return this.startContainer === this.endContainer && this.startOffset === this.endOffset }
	collapse() { } cloneRange() { return O.assign(new Range(), this) } detach() { }
	createContextualFragment(s) { var f = doc.createDocumentFragment(); d.parse(s, f); return f }
	getBoundingClientRect() { var n = this._n || this.startContainer; return (n.getBoundingClientRect ? n : n.parentNode || doc.body).getBoundingClientRect() }
	getClientRects() { return [this.getBoundingClientRect()] }
	toString() { return this.startContainer.textContent || '' }
	deleteContents() { } insertNode(n) { this.startContainer.appendChild(n) }
}
lib('Range', Range);
var selection = { rangeCount: 0, isCollapsed: true, anchorNode: null, focusNode: null, type: 'None', getRangeAt() { return new Range() }, removeAllRanges() { }, addRange() { }, collapse() { }, empty() { }, selectAllChildren() { }, toString() { return '' } };
def(W, 'getSelection', () => selection);

class DOMParser {
	parseFromString(s) {
		var h = doc.createElement('html'), head = doc.createElement('head'), body = doc.createElement('body');
		h.appendChild(head);
		h.appendChild(body);
		body.innerHTML = String(s);
		for (var e of body.querySelectorAll('title,meta,link,base')) head.appendChild(e);
		var r = O.create(d.Document);
		var o = { documentElement: h, head, body, firstChild: h, childNodes: [h], children: [h], nodeType: 9, title: (head.querySelector('title') || { textContent: '' }).textContent };
		for (var k in o) def(r, k, o[k]);
		for (let k of ['querySelector', 'querySelectorAll', 'getElementsByTagName', 'getElementsByClassName']) def(r, k, x => h[k](x));
		def(r, 'getElementById', i => h.querySelector('#' + CSS.escape(i)));
		return r;
	}
}
lib('DOMParser', DOMParser);
lib('XMLSerializer', class XMLSerializer { serializeToString(n) { return n._outer || n.textContent } });

class CSSStyleSheet {
	constructor(n) { def(this, 'ownerNode', n instanceof Node ? n : null); this.cssRules = []; this.disabled = false }
	insertRule(r, i) {
		this.cssRules.splice(i || 0, 0, { cssText: r, selectorText: r.split('{')[0].trim() });
		var n = this.ownerNode;
		if (n) n.appendChild(doc.createTextNode(r + '\n'));
		return i || 0;
	}
	deleteRule(i) { this.cssRules.splice(i, 1) }
	addRule(s, r) { return this.insertRule(s + '{' + r + '}', this.cssRules.length) }
	replaceSync() { } replace() { return Promise.resolve(this) }
	get rules() { return this.cssRules }
}
lib('CSSStyleSheet', CSSStyleSheet);
var CSS = { escape: s => String(s).replace(/[^\w\u0080-\uffff-]/g, '\\$&').replace(/^-?\d/, c => '\\' + c.charCodeAt(c.length - 1).toString(16) + ' '), supports: (a, b) => {
	var p = b === undefined ? String(a).replace(/^\(|\)$/g, '') : a + ':' + b;
	return !/subgrid|masonry|sticky|backdrop|filter|clip-path|aspect|container/.test(p);
} };
def(W, 'CSS', CSS);

/* ---- the window ---- */

mix(W, {});
O.setPrototypeOf(W, iface('Window', {}, EventTarget).prototype);
for (let k of ['window', 'self', 'top', 'parent', 'frames']) getter(W, k, () => W, v => { });
def(W, 'opener', null); def(W, 'frameElement', null); def(W, 'length', 0); def(W, 'name', ''); def(W, 'closed', false); def(W, 'status', '');
def(W, 'isSecureContext', /^https:/.test(d.url())); def(W, 'crossOriginIsolated', false); def(W, 'devicePixelRatio', 1); def(W, 'origin', '');
handlers(W, COMMON);
handlers(W, 'hashchange popstate message beforeunload unload pageshow pagehide storage online offline unhandledrejection DOMContentLoaded');
for (let k of ['addEventListener', 'removeEventListener', 'dispatchEvent']) { let f = EventTarget.prototype[k]; def(W, k, function (a, b, c) { return f.call(self(this), a, b, c) }) }

/* the address: scripts may show another one of the same site */
var shown = d.url(), hashWas = null;
var location = {
	get href() { return shown }, set href(v) { location.assign(v) },
	assign(v) {
		v = d.url(String(v), shown);
		if (v === null) throw new DOMException('bad address', 'SyntaxError');
		var a = shown.split('#')[0], b = v.split('#');
		if (b.length > 1 && b[0] === a) {
			var old = shown;
			if (old === v) return;
			if (a === d.url().split('#')[0]) {
				hashWas = old;          /* NetSurf goes there and tells it */
				shown = v;
				d.go(v, false);
				return;
			}
			shown = v;
			history._put(null);
			hash();
			later(() => dispatch(W, new HashChangeEvent('hashchange', { oldURL: old, newURL: v })));
		} else d.go(v, false);
	},
	replace(v) { v = d.url(String(v), shown); if (v !== null) d.go(v, true) }, reload() { d.go(shown, true) }, toString() { return shown },
	get ancestorOrigins() { return [] }
};
function hash() { var h = decodeURIComponent(new URL(shown).hash.slice(1)), e = h && doc.getElementById(h); if (e) e.scrollIntoView() }
urlParts(location, () => shown, (o, v) => location.assign(v));
def(W, 'Location', function Location() { illegal() });
O.setPrototypeOf(location, W.Location.prototype);
getter(W, 'location', () => location, v => location.assign(v));

var past = [{ s: null, u: shown }], at = 0;
var history = {
	get length() { return past.length }, get state() { return past[at].s }, scrollRestoration: 'auto',
	_put(s) { past.length = ++at; past.push({ s, u: shown }) },
	pushState(s, t, u) { move(u); history._put(s) },
	replaceState(s, t, u) { move(u); past[at] = { s, u: shown } },
	_can(n) { return !!past[at + n] },
	back() { history.go(-1) }, forward() { history.go(1) },
	go(n) {
		n = n | 0;
		if (!n) return location.reload();
		if (past[at + n]) {
			at += n;
			shown = past[at].u;
			W.setTimeout(() => dispatch(W, new PopStateEvent('popstate', { state: past[at].s })), 0);
		} else d.history(n);
	}
};
for (let k of ['_put', '_can']) O.defineProperty(history, k, { enumerable: false });
function move(u) {
	if (u === undefined || u === null) return;
	u = d.url(String(u), shown);
	if (u === null || new URL(u).origin !== new URL(shown).origin) throw new DOMException('not the same site', 'SecurityError');
	shown = u;
}
def(W, 'History', function History() { illegal() });
def(W, 'history', history);

var start = d.now();
var performance = {
	now: () => d.now() - start, timeOrigin: Date.now(), timing: { navigationStart: Date.now() }, navigation: { type: 0 }, memory: undefined,
	mark() { return {} }, measure() { return {} }, getEntriesByType: () => [], getEntriesByName: () => [], getEntries: () => [], clearMarks() { }, clearMeasures() { }, setResourceTimingBufferSize() { }
};
def(W, 'performance', performance);

var lang = d.lang().split(',')[0].split(';')[0].trim() || 'en';
def(W, 'navigator', {
	userAgent: d.agent(), appName: 'Netscape', appCodeName: 'Mozilla', appVersion: '5.0', product: 'Gecko', platform: 'Dreamcast', vendor: '',
	language: lang, languages: [lang], onLine: true, cookieEnabled: true, doNotTrack: '1', maxTouchPoints: 0, hardwareConcurrency: 1, deviceMemory: 0.25,
	plugins: [], mimeTypes: [], webdriver: false, javaEnabled: () => false, sendBeacon: () => true, vibrate: () => false,
	permissions: { query: () => Promise.resolve({ state: 'denied', addEventListener() { } }) }, getGamepads: () => []
});
getter(W, 'innerWidth', () => d.view()[2]); getter(W, 'innerHeight', () => d.view()[3]);
getter(W, 'outerWidth', () => 640); getter(W, 'outerHeight', () => 480);
for (let k of ['scrollX', 'pageXOffset']) getter(W, k, () => d.view()[0]);
for (let k of ['scrollY', 'pageYOffset']) getter(W, k, () => d.view()[1]);
def(W, 'screenX', 0); def(W, 'screenY', 0); def(W, 'screenLeft', 0); def(W, 'screenTop', 0);
def(W, 'screen', { width: 640, height: 480, availWidth: 640, availHeight: 480, colorDepth: 16, pixelDepth: 16, orientation: { type: 'landscape-primary', angle: 0, addEventListener() { } } });
def(W, 'scrollTo', (x, y) => { if (typeof x === 'object') { y = x.top; x = x.left } var v = d.view(); d.scroll(x === undefined ? v[0] : x, y === undefined ? v[1] : y) });
def(W, 'scroll', W.scrollTo);
def(W, 'scrollBy', (x, y) => { if (typeof x === 'object') { y = x.top; x = x.left } var v = d.view(); d.scroll(v[0] + (x || 0), v[1] + (y || 0)) });
def(W, 'open', u => { if (u) d.go(String(u), false); return null });
for (let k of ['close', 'stop', 'focus', 'blur', 'print', 'moveTo', 'resizeTo', 'alert', 'captureEvents']) def(W, k, function () { if (k === 'alert') d.log('alert: ' + arguments[0]) });
def(W, 'confirm', () => true); def(W, 'prompt', (t, v) => v === undefined ? null : v);
def(W, 'postMessage', m => { W.setTimeout(() => dispatch(W, new MessageEvent('message', { data: m, origin: location.origin, source: W })), 0) });
def(W, 'getComputedStyle', (e, p) => {
	if (!(e instanceof Element)) throw new TypeError('not an element');
	return new Proxy({}, {
		get(t, k) {
			if (typeof k !== 'string') return undefined;
			if (k === 'getPropertyValue') return n => value(n);
			if (k === 'cssText') return '';
			return value(k.replace(/[A-Z]/g, c => '-' + c.toLowerCase()));
		}, has: () => true
	});
	function value(n) {
		if (p) return n === 'content' ? 'none' : '';
		var v = d.computed(e, n);
		if (v === undefined) v = e.style.getPropertyValue(n) || ({ 'z-index': 'auto', float: 'none', transform: 'none', 'overflow-x': 'visible', 'overflow-y': 'visible', overflow: 'visible', 'transition-duration': '0s', 'animation-duration': '0s', 'animation-name': 'none' })[n] || '';
		return v;
	}
});
class MediaQueryList extends EventTarget {
	constructor(q) { super(); this.media = q; this.matches = mediaMatch(q); this.onchange = null }
	addListener() { } removeListener() { }
}
function mediaMatch(q) {
	return String(q).split(',').some(s => {
		s = s.trim().toLowerCase();
		var not = /^not\s/.test(s), ok = !/print|speech/.test(s), v = d.view();
		s.replace(/\(\s*([\w-]+)\s*(?::\s*([^)]+))?\)/g, (m, k, x) => {
			var n = parseFloat(x) * (/r?em/.test(x) ? 16 : 1);
			switch (k) {
			case 'min-width': ok = ok && v[2] >= n; break;
			case 'max-width': ok = ok && v[2] <= n; break;
			case 'min-height': ok = ok && v[3] >= n; break;
			case 'max-height': ok = ok && v[3] <= n; break;
			case 'orientation': ok = ok && x.trim() === (v[2] >= v[3] ? 'landscape' : 'portrait'); break;
			case 'prefers-reduced-motion': ok = ok && (x === undefined || x.trim() === 'reduce'); break;
			case 'prefers-color-scheme': ok = ok && x.trim() === 'light'; break;
			case 'hover': case 'any-hover': ok = ok && (x === undefined || x.trim() === 'hover'); break;
			case 'pointer': case 'any-pointer': ok = ok && x !== undefined && x.trim() === 'fine'; break;
			default: ok = false;
			}
		});
		return ok !== not;
	});
}
lib('MediaQueryList', MediaQueryList);
def(W, 'matchMedia', q => new MediaQueryList(q));

/* ---- time ---- */

var due = (f, a) => typeof f === 'function' ? () => { try { f.apply(W, a) } catch (e) { report(e) } } : () => { try { (0, eval)(String(f)) } catch (e) { report(e) } };
def(W, 'setTimeout', function setTimeout(f, ms, ...a) { return d.timer(due(f, a), +ms || 0, false) });
def(W, 'setInterval', function setInterval(f, ms, ...a) { return d.timer(due(f, a), +ms || 0, true) });
def(W, 'clearTimeout', function clearTimeout(i) { d.clear(i) });
def(W, 'clearInterval', function clearInterval(i) { d.clear(i) });
def(W, 'setImmediate', (f, ...a) => d.timer(due(f, a), 0, false));
def(W, 'queueMicrotask', f => { later(due(f, [])) });
var frames = [], frameId = 0, last = 0;
def(W, 'requestAnimationFrame', f => {
	frames.push({ i: ++frameId, f });
	if (frames.length === 1) d.timer(() => {
		var l = frames, t = performance.now();
		frames = [];
		last = t;
		for (var x of l) if (x.f) try { x.f.call(W, t) } catch (e) { report(e) }
	}, Math.max(1, 33 - (performance.now() - last)), false);
	return frameId;
});
def(W, 'cancelAnimationFrame', i => { for (var x of frames) if (x.i === i) x.f = null });
def(W, 'requestIdleCallback', f => W.setTimeout(() => f({ didTimeout: false, timeRemaining: () => 10 }), 20));
def(W, 'cancelIdleCallback', i => d.clear(i));

var text = a => AP.map.call(a, x => { try { return typeof x === 'object' && x !== null && !(x instanceof Error) && !(x instanceof Node) ? JSON.stringify(x) : String(x) } catch (e) { return '?' } }).join(' ');
var log = function () { d.log(text(arguments)) }, none = () => { };
def(W, 'console', { log, info: log, warn: log, error: log, debug: log, trace: log, dir: log, table: log, group: log, groupCollapsed: log, groupEnd: none, time: none, timeEnd: none, timeLog: none, count: none, clear: none,
	assert(c) { if (!c) log('assertion failed', ...AP.slice.call(arguments, 1)) } });

/* ---- storage ---- */

var storage = iface('Storage', {
	getItem(k) { var v = O.getOwnPropertyDescriptor(this, String(k)); return v ? v.value : null },
	setItem(k, v) { this[k] = String(v) }, removeItem(k) { delete this[k] },
	clear() { for (var k of O.keys(this)) delete this[k] }, key(i) { return O.keys(this)[i] || null }, get length() { return O.keys(this).length }
}, null).prototype;
getter(W, 'localStorage', () => of(doc, 'l', () => d.map(2, storage)));
getter(W, 'sessionStorage', () => of(doc, 'v', () => d.map(3, storage)));

/* ---- addresses ---- */

class URLSearchParams {
	constructor(s) {
		def(this, '_l', []);
		if (s === undefined || s === null) return;
		if (typeof s === 'object') {
			if (s[Symbol.iterator]) for (var [k, v] of s) this._l.push([String(k), String(v)]);
			else for (var n in s) this._l.push([n, String(s[n])]);
		} else this._parse(String(s).replace(/^\?/, ''));
	}
	_parse(s) { this._l.length = 0; if (s) for (var p of s.split('&')) if (p) { var i = p.indexOf('='); this._l.push(i < 0 ? [plain(p), ''] : [plain(p.slice(0, i)), plain(p.slice(i + 1))]) } }
	_put() { if (this._u) this._u._search(this.toString()) }
	append(k, v) { this._l.push([String(k), String(v)]); this._put() }
	delete(k) { this._l.splice(0, this._l.length, ...this._l.filter(p => p[0] !== k)); this._put() }
	get(k) { var p = this._l.find(p => p[0] === k); return p ? p[1] : null }
	getAll(k) { return this._l.filter(p => p[0] === k).map(p => p[1]) }
	has(k) { return this._l.some(p => p[0] === k) }
	set(k, v) { var p = this._l.find(p => p[0] === k); if (p) { p[1] = String(v); this._l.splice(0, this._l.length, ...this._l.filter(q => q[0] !== k || q === p)) } else this._l.push([String(k), String(v)]); this._put() }
	sort() { this._l.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0); this._put() }
	forEach(f, t) { for (var [k, v] of this._l) f.call(t, v, k, this) }
	keys() { return this._l.map(p => p[0])[Symbol.iterator]() }
	values() { return this._l.map(p => p[1])[Symbol.iterator]() }
	entries() { return this._l.map(p => p.slice())[Symbol.iterator]() }
	[Symbol.iterator]() { return this.entries() }
	get size() { return this._l.length }
	toString() { return this._l.map(p => coded(p[0]) + '=' + coded(p[1])).join('&') }
}
var plain = s => { s = s.replace(/\+/g, ' '); try { return decodeURIComponent(s) } catch (e) { return s } };
var coded = s => encodeURIComponent(s).replace(/%20/g, '+').replace(/[!'()~]/g, c => '%' + c.charCodeAt(0).toString(16).toUpperCase());
lib('URLSearchParams', URLSearchParams);

var PORTS = { 'http:': '80', 'https:': '443', 'ftp:': '21' };
class URL {
	constructor(u, b) {
		var s = b === undefined ? (/^[a-z][\w+.-]*:/i.test(String(u).trim()) ? d.url(String(u).trim(), 'about:blank') : null) : d.url(String(u).trim(), String(b));
		if (s === null) throw new TypeError('Invalid URL: ' + u);
		def(this, '_p', null);
		this._set(s);
	}
	_set(s) {
		var m = /^([a-z][\w+.-]*:)(?:\/\/(?:([^\/?#@:]*)(?::([^\/?#@]*))?@)?([^\/?#:]*|\[[^\]]*\])(?::(\d*))?)?([^?#]*)(\?[^#]*)?(#.*)?$/i.exec(s) || [];
		this._p = { protocol: (m[1] || '').toLowerCase(), username: m[2] || '', password: m[3] || '', hostname: (m[4] || '').toLowerCase(), port: m[5] || '', pathname: m[6] || (m[4] ? '/' : ''),
			search: m[7] === '?' ? '' : m[7] || '', hash: m[8] === '#' ? '' : m[8] || '', slashes: m[4] !== undefined };
		if (this._p.port === PORTS[this._p.protocol]) this._p.port = '';
		if (this._q) this._q._parse(this._p.search.slice(1));
	}
	_search(s) { this._p.search = s ? '?' + s : '' }
	get href() { var p = this._p; return p.protocol + (p.slashes ? '//' + (p.username ? p.username + (p.password ? ':' + p.password : '') + '@' : '') + this.host : '') + p.pathname + p.search + p.hash }
	set href(v) { this._set(new URL(v).href) }
	get host() { return this._p.hostname + (this._p.port ? ':' + this._p.port : '') }
	set host(v) { var a = String(v).split(':'); this._p.hostname = a[0]; if (a[1] !== undefined) this._p.port = a[1] === PORTS[this._p.protocol] ? '' : a[1] }
	get origin() { return PORTS[this._p.protocol] ? this._p.protocol + '//' + this.host : 'null' }
	get searchParams() { if (!this._q) { def(this, '_q', new URLSearchParams(this._p.search)); def(this._q, '_u', this) } return this._q }
	toString() { return this.href } toJSON() { return this.href }
	static canParse(u, b) { try { new URL(u, b); return true } catch (e) { return false } }
	static createObjectURL(b) { return b && b._b ? 'data:' + (b.type || 'text/plain') + ';base64,' + btoa(String.fromCharCode.apply(null, b._b.slice(0, 65536))) : 'about:blank' }
	static revokeObjectURL() { }
}
for (let k of ['protocol', 'username', 'password', 'hostname', 'port', 'pathname', 'search', 'hash'])
	getter(URL.prototype, k, function () { return this._p[k] }, function (v) {
		v = String(v);
		if (k === 'search') { v = v && v[0] !== '?' ? '?' + v : v; if (v === '?') v = ''; if (this._q) this._q._parse(v.slice(1)) }
		if (k === 'hash') { v = v && v[0] !== '#' ? '#' + v : v; if (v === '#') v = '' }
		if (k === 'pathname' && v[0] !== '/') v = '/' + v;
		if (k === 'protocol') v = v.replace(/:?$/, ':');
		if (k === 'port' && v === PORTS[this._p.protocol]) v = '';
		this._p[k] = v;
	});
lib('URL', URL);
def(W, 'webkitURL', URL);

/* ---- bytes and texts ---- */

var B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
def(W, 'btoa', s => {
	s = String(s);
	for (var r = '', i = 0, a, b, c; i < s.length; i += 3) {
		a = s.charCodeAt(i); b = s.charCodeAt(i + 1); c = s.charCodeAt(i + 2);
		if (a > 255 || b > 255 || c > 255) throw new DOMException('not Latin1', 'InvalidCharacterError');
		r += B64[a >> 2] + B64[(a & 3) << 4 | b >> 4] + (i + 1 < s.length ? B64[(b & 15) << 2 | c >> 6] : '=') + (i + 2 < s.length ? B64[c & 63] : '=');
	}
	return r;
});
def(W, 'atob', s => {
	s = String(s).replace(/[\s]|=+$/g, '');
	if (/[^\w+/]|_/.test(s) || s.length % 4 === 1) throw new DOMException('not base64', 'InvalidCharacterError');
	for (var r = '', b = 0, n = 0, i = 0; i < s.length; i++) {
		b = (b << 6 | B64.indexOf(s[i])) & 0xFFFFFF;
		n += 6;
		if (n >= 8) { n -= 8; r += String.fromCharCode(b >> n & 255) }
	}
	return r;
});
lib('TextEncoder', class TextEncoder { get encoding() { return 'utf-8' } encode(s) { return new Uint8Array(d.utf8(s === undefined ? '' : String(s))) } });
lib('TextDecoder', class TextDecoder { constructor(e) { this.encoding = e || 'utf-8' } decode(b) { return b === undefined ? '' : bytes(b) } });
var bytes = b => b instanceof ArrayBuffer ? d.utf8(b) : d.utf8(b.buffer, b.byteOffset, b.byteLength);
def(W, 'crypto', {
	getRandomValues(a) { for (var i = 0; i < a.length; i++) a[i] = Math.random() * 4294967296; return a },
	randomUUID() { return 'xxxxxxxx-xxxx-4xxx-8xxx-xxxxxxxxxxxx'.replace(/x/g, () => (Math.random() * 16 | 0).toString(16)) }
});
def(W, 'structuredClone', function clone(v, o, m) {
	m = m instanceof Map ? m : new Map();
	if (typeof v !== 'object' || v === null) { if (typeof v === 'function') throw new DOMException('functions can not be cloned', 'DataCloneError'); return v }
	if (m.has(v)) return m.get(v);
	var r;
	if (v instanceof Date) return new Date(+v);
	if (v instanceof RegExp) return new RegExp(v.source, v.flags);
	if (ArrayBuffer.isView(v)) return v.slice();
	if (v instanceof ArrayBuffer) return v.slice(0);
	if (v instanceof Map) { m.set(v, r = new Map()); v.forEach((x, k) => r.set(clone(k, 0, m), clone(x, 0, m))); return r }
	if (v instanceof Set) { m.set(v, r = new Set()); v.forEach(x => r.add(clone(x, 0, m))); return r }
	m.set(v, r = Array.isArray(v) ? [] : {});
	for (var k of O.keys(v)) r[k] = clone(v[k], 0, m);
	return r;
});

class Blob {
	constructor(p, o) {
		var l = [], n = 0, i = 0;
		for (var x of p || []) { x = x instanceof Blob ? x._b : x instanceof ArrayBuffer ? new Uint8Array(x) : ArrayBuffer.isView(x) ? new Uint8Array(x.buffer, x.byteOffset, x.byteLength) : new Uint8Array(d.utf8(String(x))); l.push(x); n += x.length }
		def(this, '_b', new Uint8Array(n));
		for (x of l) { this._b.set(x, i); i += x.length }
		this.type = o && o.type || '';
	}
	get size() { return this._b.length }
	text() { return Promise.resolve(bytes(this._b)) } arrayBuffer() { return Promise.resolve(this._b.slice().buffer) }
	slice(a, b, t) { return new Blob([this._b.slice(a, b)], { type: t }) }
}
lib('Blob', Blob);
lib('File', class File extends Blob { constructor(p, n, o) { super(p, o); this.name = n; this.lastModified = Date.now() } });
lib('FileReader', class FileReader extends EventTarget {
	_read(b, f) { this.readyState = 1; later(() => { this.readyState = 2; this.result = f(b._b); fire(this, 'load'); fire(this, 'loadend') }) }
	readAsText(b) { this._read(b, bytes) } readAsArrayBuffer(b) { this._read(b, x => x.slice().buffer) }
	readAsDataURL(b) { this._read(b, () => URL.createObjectURL(b)) } abort() { }
});
class FormData {
	constructor(f, b) {
		def(this, '_l', []);
		if (f) for (var e of f.elements) {
			if (!e.name || e.disabled || (e.localName === 'button' && e !== b) || ((e.type === 'checkbox' || e.type === 'radio') && !e.checked) || (/submit|image|button|reset|file/.test(e.type) && e !== b)) continue;
			if (e.localName === 'select') for (var o of e.selectedOptions) this.append(e.name, o.value);
			else this.append(e.name, e.type === 'checkbox' || e.type === 'radio' ? e.getAttribute('value') || 'on' : e.value);
		}
	}
	append(k, v) { this._l.push([String(k), v instanceof Blob ? v : String(v)]) }
}
for (let k of ['delete', 'get', 'getAll', 'has', 'set', 'forEach', 'keys', 'values', 'entries', Symbol.iterator]) def(FormData.prototype, k, URLSearchParams.prototype[k]);
def(FormData.prototype, '_put', () => { });
lib('FormData', FormData);

/* ---- the network ---- */

function fire(t, type, o) { dispatch(t, new ProgressEvent(type, o)) }
/* what goes out: [text or null, headers] */
function body(b, h) {
	if (b === undefined || b === null) return null;
	var type = 'text/plain;charset=UTF-8';
	if (b instanceof URLSearchParams || b instanceof FormData) { b = b._l.map(p => coded(p[0]) + '=' + coded(p[1])).join('&'); type = 'application/x-www-form-urlencoded;charset=UTF-8' }
	else if (b instanceof Blob) { type = b.type; b = bytes(b._b) }
	else if (b instanceof ArrayBuffer || ArrayBuffer.isView(b)) { b = bytes(b); type = '' }
	if (type && !h.has('content-type')) h.set('content-type', type);
	return String(b);
}
function send(method, url, data, headers, done) {
	method = String(method || 'GET').toUpperCase();
	var foreign = new URL(d.url(url)).origin !== location.origin, own = [];
	headers.forEach((v, k) => {
		/* what another site has not agreed to does not go there */
		if (foreign && !/^(accept|accept-language|content-language)$/.test(k) && !(k === 'content-type' && /^(text\/plain|application\/x-www-form-urlencoded|multipart\/form-data)/.test(v))) throw new TypeError('header not allowed: ' + k);
		own.push(k + ': ' + v);
	});
	if (method !== 'GET' && method !== 'POST' && method !== 'HEAD') throw new TypeError('method not supported: ' + method);
	if (foreign) own.push('Origin: ' + location.origin);
	return d.request(url, method === 'POST' ? (data === null ? '' : data) : null, own, done);
}
class Headers {
	constructor(h) { def(this, '_m', new Map()); if (h) { if (h instanceof Headers) h = h._m; if (h[Symbol.iterator]) for (var [k, v] of h) this.append(k, v); else for (var n in h) this.append(n, h[n]) } }
	append(k, v) { k = String(k).toLowerCase(); this._m.set(k, this._m.has(k) ? this._m.get(k) + ', ' + v : String(v)) }
	set(k, v) { this._m.set(String(k).toLowerCase(), String(v)) } get(k) { var v = this._m.get(String(k).toLowerCase()); return v === undefined ? null : v }
	has(k) { return this._m.has(String(k).toLowerCase()) } delete(k) { this._m.delete(String(k).toLowerCase()) }
	forEach(f, t) { this._m.forEach((v, k) => f.call(t, v, k, this)) }
	keys() { return this._m.keys() } values() { return this._m.values() } entries() { return this._m.entries() } [Symbol.iterator]() { return this._m.entries() }
}
lib('Headers', Headers);
var headersOf = s => { var h = new Headers(); for (var l of s.split(/\r?\n/)) { var i = l.indexOf(':'); if (i > 0) h.append(l.slice(0, i).trim(), l.slice(i + 1).trim()) } return h };

class Body {
	_take(f) { if (this.bodyUsed) return Promise.reject(new TypeError('body used')); this.bodyUsed = true; try { return Promise.resolve(f(this._d)) } catch (e) { return Promise.reject(e) } }
	text() { return this._take(b => d.utf8(b)) }
	json() { return this._take(b => JSON.parse(d.utf8(b))) }
	arrayBuffer() { return this._take(b => b) }
	blob() { return this._take(b => new Blob([b], { type: this.headers.get('content-type') || '' })) }
	formData() { return this._take(b => { var f = new FormData(); new URLSearchParams(d.utf8(b)).forEach((v, k) => f.append(k, v)); return f }) }
}
class Response extends Body {
	constructor(b, o) {
		super();
		o = o || {};
		this.status = o.status === undefined ? 200 : o.status;
		this.statusText = o.statusText || '';
		this.headers = new Headers(o.headers);
		this.ok = this.status >= 200 && this.status < 300;
		this.type = 'basic'; this.url = o.url || ''; this.redirected = false; this.bodyUsed = false; this.body = null;
		var h = new Headers();
		def(this, '_d', b instanceof ArrayBuffer ? b : d.utf8(body(b, h) || ''));
	}
	clone() { return new Response(this._d, this) }
	static json(v, o) { return new Response(JSON.stringify(v), O.assign({ headers: { 'content-type': 'application/json' } }, o)) }
	static error() { return new Response(null, { status: 0 }) }
}
lib('Response', Response);
class Request extends Body {
	constructor(u, o) {
		super();
		var r = u instanceof Request ? u : {};
		o = o || {};
		this.url = u instanceof Request ? u.url : d.url(String(u));
		this.method = (o.method || r.method || 'GET').toUpperCase();
		this.headers = new Headers(o.headers || r.headers);
		this.signal = o.signal || r.signal || null;
		def(this, '_body', 'body' in o ? o.body : r._body);
	}
	clone() { return new Request(this) }
}
lib('Request', Request);
def(W, 'fetch', function fetch(u, o) {
	return new Promise((yes, no) => {
		var r = new Request(u, o), h = new Headers(r.headers), b = body(r._body, h), id;
		if (r.signal && r.signal.aborted) return no(r.signal.reason);
		id = send(r.method, r.url, b, h, (status, head, data, url) => {
			if (!status) return no(new TypeError('Failed to fetch'));
			var a = new Response(data, { status, headers: headersOf(head), url });
			a.redirected = url !== r.url;
			yes(a);
		});
		if (r.signal) r.signal.addEventListener('abort', () => { d.abort(id); no(r.signal.reason) });
	});
});
class AbortSignal extends EventTarget {
	constructor() { super(); this.aborted = false; this.reason = undefined; this.onabort = null }
	throwIfAborted() { if (this.aborted) throw this.reason }
	static timeout(ms) { var c = new AbortController(); W.setTimeout(() => c.abort(new DOMException('timeout', 'TimeoutError')), ms); return c.signal }
	static abort(r) { var c = new AbortController(); c.abort(r); return c.signal }
}
lib('AbortSignal', AbortSignal);
class AbortController {
	constructor() { this.signal = new AbortSignal() }
	abort(r) {
		var s = this.signal;
		if (s.aborted) return;
		s.aborted = true;
		s.reason = r === undefined ? new DOMException('aborted', 'AbortError') : r;
		var e = new Event('abort');
		dispatch(s, e);
		if (typeof s.onabort === 'function') s.onabort(e);
	}
}
lib('AbortController', AbortController);

class XMLHttpRequestEventTarget extends EventTarget { }
handlers(XMLHttpRequestEventTarget.prototype, 'load loadend loadstart error abort timeout progress readystatechange');
class XMLHttpRequest extends XMLHttpRequestEventTarget {
	constructor() {
		super();
		this.readyState = 0; this.status = 0; this.statusText = ''; this.responseURL = ''; this.responseType = ''; this.response = '';
		this.timeout = 0; this.withCredentials = false; this.upload = new XMLHttpRequestEventTarget();
	}
	open(m, u) { this._m = m; this._u = d.url(String(u)); this._h = new Headers(); this._go(1) }
	setRequestHeader(k, v) { this._h.append(k, v) }
	overrideMimeType() { }
	_go(n) { this.readyState = n; dispatch(this, new Event('readystatechange')) }
	send(b) {
		if (this.readyState !== 1) throw new DOMException('not open', 'InvalidStateError');
		var t = 0;
		fire(this, 'loadstart');
		if (this.timeout > 0) t = W.setTimeout(() => { d.abort(this._id); this._end('timeout') }, this.timeout);
		try {
			this._id = send(this._m, this._u, body(b, this._h), this._h, (status, head, data, url) => {
				if (t) d.clear(t);
				if (!status) return this._end('error');
				this.status = status;
				this.statusText = status === 200 ? 'OK' : '';
				this.responseURL = url;
				this._r = headersOf(head);
				var y = this.responseType, s;
				this._go(2);
				if (y === 'arraybuffer') this.response = data;
				else if (y === 'blob') this.response = new Blob([data], { type: this._r.get('content-type') || '' });
				else {
					s = this._t = d.utf8(data);
					if (y === 'json') try { s = JSON.parse(s) } catch (e) { s = null }
					if (y === 'document') s = new DOMParser().parseFromString(s);
					this.response = s;
				}
				this._go(3);
				var n = { loaded: data.byteLength, total: data.byteLength, lengthComputable: true };
				fire(this, 'progress', n);
				this._go(4);
				fire(this, 'load', n);
				fire(this, 'loadend', n);
			});
		} catch (e) { d.log('XMLHttpRequest: ' + e); later(() => this._end('error')) }
	}
	_end(what) { this.status = 0; this._id = 0; this._go(4); fire(this, what); fire(this, 'loadend') }
	abort() { if (this._id && this.readyState < 4) { d.abort(this._id); this._end('abort') } this.readyState = 0 }
	get responseText() { return this._t || '' }
	get responseXML() { return null }
	getResponseHeader(k) { return this._r ? this._r.get(k) : null }
	getAllResponseHeaders() { var s = ''; if (this._r) this._r.forEach((v, k) => { s += k + ': ' + v + '\r\n' }); return s }
}
for (let [i, k] of ['UNSENT', 'OPENED', 'HEADERS_RECEIVED', 'LOADING', 'DONE'].entries()) { def(XMLHttpRequest, k, i); def(XMLHttpRequest.prototype, k, i) }
lib('XMLHttpRequest', XMLHttpRequest);

/* ---- observers ---- */

function observer(name, first) {
	return lib(name, ({ [name]: class {
		constructor(f, o) { def(this, '_f', f); def(this, '_l', new Set()); this.root = null; this.rootMargin = '0px'; this.thresholds = [0] }
		observe(e) {
			if (this._l.has(e) || !first) return;
			this._l.add(e);
			W.setTimeout(() => { if (this._l.has(e)) try { this._f.call(this, [first(e)], this) } catch (x) { report(x) } }, 1);
		}
		unobserve(e) { this._l.delete(e) }
		disconnect() { this._l.clear() }
		takeRecords() { return [] }
	} })[name]);
}
/* everything counts as visible: pages load their pictures then */
observer('IntersectionObserver', e => { var r = e.getBoundingClientRect(); return { target: e, isIntersecting: true, intersectionRatio: 1, boundingClientRect: r, intersectionRect: r, rootBounds: null, time: performance.now() } });
def(W, 'IntersectionObserverEntry', function () { illegal() });
def(W.IntersectionObserverEntry.prototype, 'isIntersecting', true); def(W.IntersectionObserverEntry.prototype, 'intersectionRatio', 1);
observer('ResizeObserver', e => { var r = e.getBoundingClientRect(), s = [{ inlineSize: r.width, blockSize: r.height }]; return { target: e, contentRect: new DOMRect(0, 0, r.width, r.height), contentBoxSize: s, borderBoxSize: s } });
observer('PerformanceObserver', null);
W.PerformanceObserver.supportedEntryTypes = [];

/* what changes in the tree, from the first observe() on */
var watchers = [];
lib('MutationObserver', class MutationObserver {
	constructor(f) { def(this, '_f', f); def(this, '_t', []); def(this, '_r', []) }
	observe(n, o) { if (!watchers.length) watch(); if (!watchers.includes(this)) watchers.push(this); this._t = this._t.filter(t => t.n !== n); this._t.push({ n, o: O.assign({}, o) }) }
	disconnect() { this._t = []; this._r = []; watchers = watchers.filter(w => w !== this); if (!watchers.length) watchers = [] }
	takeRecords() { var r = this._r; this._r = []; return r }
});
def(W, 'WebKitMutationObserver', W.MutationObserver);
var telling = false, watching = false;
function changed(n, type, more) {
	if (!watchers.length) return;
	for (var w of watchers) for (var t of w._t) {
		var o = t.o;
		if (t.n !== n && !(o.subtree && t.n.contains(n))) continue;
		if (type === 'childList' ? !o.childList : type === 'attributes' ? !(o.attributes || (o.attributes === undefined && (o.attributeFilter || o.attributeOldValue))) || (o.attributeFilter && !o.attributeFilter.includes(more.attributeName)) : !o.characterData) continue;
		w._r.push(O.assign({ type, target: n, addedNodes: none2, removedNodes: none2, attributeName: null, oldValue: null, previousSibling: null, nextSibling: null }, more));
		break;
	}
	if (!telling) {
		telling = true;
		later(() => { telling = false; for (var w of watchers.slice()) if (w._r.length) try { w._f.call(w, w.takeRecords(), w) } catch (e) { report(e) } });
	}
}
var none2 = O.setPrototypeOf([], NodeList.prototype);
var nodes = l => O.setPrototypeOf(l, NodeList.prototype);
function watch() {
	if (watching) return;
	watching = true;
	var p = d.Node, e = d.Element, wrap = (o, k, f) => { var g = o[k]; def(o, k, f(g)) };
	var list = n => n.nodeType === 11 ? n.childNodes : nodes([n]);
	wrap(p, 'appendChild', g => function (n) { var l = list(n), q = n.parentNode, r = g.call(this, n); if (q && q.nodeType !== 11) changed(q, 'childList', { removedNodes: l }); changed(this, 'childList', { addedNodes: l }); return r });
	wrap(p, 'insertBefore', g => function (n, b) { var l = list(n), q = n.parentNode, r = g.call(this, n, b); if (q && q.nodeType !== 11) changed(q, 'childList', { removedNodes: l }); changed(this, 'childList', { addedNodes: l, nextSibling: b || null }); return r });
	wrap(p, 'replaceChild', g => function (n, b) { var l = list(n), r = g.call(this, n, b); changed(this, 'childList', { addedNodes: l, removedNodes: nodes([b]) }); return r });
	wrap(p, 'removeChild', g => function (n) { var r = g.call(this, n); changed(this, 'childList', { removedNodes: nodes([n]) }); return r });
	for (var o of [e, d.Text, d.Comment]) wrap(o, 'remove', g => function () { var q = this.parentNode; g.call(this); if (q) changed(q, 'childList', { removedNodes: nodes([this]) }) });
	wrap(e, 'setAttribute', g => function (k, v) { var a = this.getAttribute(k); g.call(this, k, v); changed(this, 'attributes', { attributeName: String(k), oldValue: a }) });
	wrap(e, 'removeAttribute', g => function (k) { var a = this.getAttribute(k); g.call(this, k); if (a !== null) changed(this, 'attributes', { attributeName: String(k), oldValue: a }) });
	var set = (o, k, f) => { var x = O.getOwnPropertyDescriptor(o, k); getter(o, k, x.get, f(x.set)) };
	set(e, 'innerHTML', g => function (s) { var a = this.childNodes; g.call(this, s); changed(this, 'childList', { addedNodes: this.childNodes, removedNodes: a }) });
	set(p, 'textContent', g => function (s) { var t = this.nodeType !== 1, a = t ? null : this.childNodes; g.call(this, s); if (t) changed(this, 'characterData', {}); else changed(this, 'childList', { addedNodes: this.childNodes, removedNodes: a }) });
	for (o of [d.Text, d.Comment]) set(o, 'data', g => function (s) { var a = this.data; g.call(this, s); changed(this, 'characterData', { oldValue: a }) });
	set(e, 'className', g => function (s) { var a = this.className; g.call(this, s); changed(this, 'attributes', { attributeName: 'class', oldValue: a }) });
	var cls = d.cls;
	d.cls = (n, op, w, f) => { var r = cls(n, op, w, f); if (op !== 3) changed(n, 'attributes', { attributeName: 'class', oldValue: null }); return r };
}

/* ---- from NetSurf ---- */

/* false: NetSurf shall not do what it would */
d.fire = function (t, type, x, y, key, code) {
	var e;
	if (type === 'load' && !t) {
		ready = 'interactive';
		dispatch(doc, new Event('readystatechange'));
		dispatch(doc, new Event('DOMContentLoaded', { bubbles: true }));
		ready = 'complete';
		dispatch(doc, new Event('readystatechange'));
		e = new Event('load');
		dispatch(W, e);
		var f = doc.body && doc.body[ON] && 'load' in doc.body[ON].on ? null : doc.body && inline(doc.body, 'load');
		if (f) try { f.call(W, e) } catch (x) { report(x) }
		for (f of doc.querySelectorAll('img[onload],img[onerror]')) { d.want('load'); d.want('error'); d.picture(f, true) }
		dispatch(W, new Event('pageshow'));
		return true;
	}
	if (type === '_hash') {
		e = hashWas || shown;
		hashWas = null;
		shown = e.split('#')[0] + '#' + key;
		past[at].u = shown;
		if (e !== shown) {
			dispatch(W, new PopStateEvent('popstate', { state: past[at].s }));
			dispatch(W, new HashChangeEvent('hashchange', { oldURL: e, newURL: shown }));
		}
		return true;
	}
	if (type === '_media') {
		t.currentTime = x / 1000; t.duration = y / 1000; t.paused = true; t.ended = !!code;
		if (y) t.readyState = 4;
		for (e of y ? ['loadedmetadata', 'durationchange', 'timeupdate', 'pause'] : ['error']) dispatch(t, new Event(e));
		if (code) dispatch(t, new Event('ended'));
		return true;
	}
	if (type === '_can_go') return !history._can(code);
	if (type === '_go') {
		if (!history._can(code)) return true;
		history.go(code);
		return false;
	}
	t = t || W;
	if (type === 'mousemove') return moved(t, x, y, code);
	return event(t, type, x, y, key, code);
};
/* the pointer: also over, out, enter and leave */
var over = null;
function moved(t, x, y, code) {
	var was = over, n, l;
	over = t;
	if (was !== t) {
		for (var p of ['pointer', 'mouse']) {
			if (was) {
				event(was, p + 'out', x, y, null, code);
				for (n = was; n && n.nodeType === 1 && !n.contains(t); n = n.parentNode) event(n, p + 'leave', x, y, null, code);
			}
			event(t, p + 'over', x, y, null, code);
			for (l = [], n = t; n && n.nodeType === 1 && !(was && n.contains(was)); n = n.parentNode) l.push(n);
			while ((n = l.pop())) event(n, p + 'enter', x, y, null, code);
		}
	}
	event(t, 'pointermove', x, y, null, code);
	return event(t, 'mousemove', x, y, null, code);
}
function event(t, type, x, y, key, code) {
	var e, v;
	if (key !== null) {
		e = new KeyboardEvent(type, { bubbles: true, cancelable: true, key, code: key.length === 1 && /[a-z]/i.test(key) ? 'Key' + key.toUpperCase() : /\d/.test(key) && key.length === 1 ? 'Digit' + key : key === ' ' ? 'Space' : key, keyCode: code, which: code, view: W });
	} else if (/^(click|dbl|mouse|pointer|context)/.test(type)) {
		v = d.view();
		var C = /^pointer/.test(type) ? PointerEvent : MouseEvent, r = t.nodeType === 1 && d.rect(t);
		e = new C(type, { bubbles: !/enter|leave/.test(type), cancelable: true, view: W, detail: type === 'click' ? 1 : 0, pageX: x, pageY: y, clientX: x - v[0], clientY: y - v[1], screenX: x - v[0], screenY: y - v[1],
			offsetX: r ? x - r[0] : 0, offsetY: r ? y - r[1] : 0, button: code & 3, buttons: code >> 2 });
	} else {
		e = new Event(type, { bubbles: /input|change|submit|focusin|focusout|reset/.test(type), cancelable: /submit|reset/.test(type) });
	}
	e.isTrusted = true;
	return dispatch(t, e);
}
['load', 'error', '_hash', '_go', '_can_go'].forEach(d.want);
def(Function.prototype, 'toString', (g => function toString() { try { return g.call(this) } catch (e) { return 'function () { [native code] }' } })(Function.prototype.toString));
})
