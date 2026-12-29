#!/usr/bin/env python3
"""Compiles a Windows resource script into a C++ source file for use with the Win32 compatibility layer on macOS.

Usage: rc2cpp.py <input.rc> <output.cpp> [<output.d>]

If a third path is given, a list of the files which the output depends on is written to it, in the format used by make.

Supports the resource types used by Exodus: dialogs, icons, menus, accelerators, and version information. Expressions
for styles and identifiers are passed through to the C++ compiler, which resolves them using resource.h and the
compatibility headers.
"""
import os
import re
import sys

TOKEN = re.compile(r'\s*(?:(L?"(?:[^"\\]|\\.|"")*")|([A-Za-z_]\w*)|(0[xX][0-9A-Fa-f]+[lLuU]*|\d+[lLuU]*)|(.))', re.S)

# Statements which define a control with an implied window class: (class, default style, has text)
CONTROLS = {
	'LTEXT': ('Static', 'SS_LEFT | WS_GROUP', True),
	'CTEXT': ('Static', 'SS_CENTER | WS_GROUP', True),
	'RTEXT': ('Static', 'SS_RIGHT | WS_GROUP', True),
	'ICON': ('Static', 'SS_ICON', True),
	'PUSHBUTTON': ('Button', 'BS_PUSHBUTTON | WS_TABSTOP', True),
	'DEFPUSHBUTTON': ('Button', 'BS_DEFPUSHBUTTON | WS_TABSTOP', True),
	'GROUPBOX': ('Button', 'BS_GROUPBOX', True),
	'EDITTEXT': ('Edit', 'ES_LEFT | WS_BORDER | WS_TABSTOP', False),
	'COMBOBOX': ('ComboBox', 'WS_TABSTOP', False),
	'LISTBOX': ('ListBox', 'LBS_NOTIFY | WS_BORDER', False),
	'SCROLLBAR': ('ScrollBar', 'SBS_HORZ', False),
}
IGNORED_BLOCKS = {'TEXTINCLUDE', 'DESIGNINFO', 'STRINGTABLE', 'AFX_DIALOG_LAYOUT'}


def preprocess(text):
	"""Strips comments and preprocessor directives, only keeping content for a release build."""
	output = []
	stack = []
	for line in text.splitlines():
		stripped = line.strip()
		match = re.match(r'#\s*(\w+)\s*(.*)', stripped)
		if match:
			directive, argument = match.group(1), match.group(2).split('//')[0].strip()
			if directive in ('if', 'ifdef', 'ifndef'):
				state = True
				if argument in ('APSTUDIO_INVOKED', '_DEBUG'):
					state = (directive == 'ifndef')
				stack.append(state)
			elif directive == 'else':
				stack[-1] = not stack[-1]
			elif directive == 'endif':
				stack.pop()
			continue
		if all(stack) and not stripped.startswith('//'):
			output.append(line)
	return '\n'.join(output)


def tokenize(text):
	tokens = []
	pos = 0
	text = text.rstrip()
	while pos < len(text):
		match = TOKEN.match(text, pos)
		pos = match.end()
		tokens.append(match.group(1) or match.group(2) or match.group(3) or match.group(4))
	return tokens


def decode_string(token):
	body = token[token.index('"') + 1:-1].replace('""', '"')
	escapes = {'n': '\n', 't': '\t', 'r': '\r', '0': '\0', '\\': '\\', '"': '"', 'a': '\a'}
	return re.sub(r'\\(.)', lambda m: escapes.get(m.group(1), m.group(1)), body, flags=re.S)


def cpp_string(value):
	result = []
	for char in value:
		code = ord(char)
		if char in '"\\':
			result.append('\\' + char)
		elif 32 <= code < 127:
			result.append(char)
		elif code < 128:
			result.append('\\%03o' % code)
		else:
			result.append('\\u%04X' % code if code < 0x10000 else '\\U%08X' % code)
	return 'L"' + ''.join(result).replace('??', '?""?') + '"'


class Parser:
	def __init__(self, tokens, directory):
		self.tokens = tokens
		self.pos = 0
		self.directory = directory
		self.dialogs = []
		self.icons = []
		self.menus = []
		self.accelerators = []
		self.version_strings = []

	def peek(self, offset=0):
		index = self.pos + offset
		return self.tokens[index] if index < len(self.tokens) else None

	def next(self):
		token = self.peek()
		if token is None:
			raise SystemExit('Unexpected end of resource script')
		self.pos += 1
		return token

	def accept(self, *values):
		if self.peek() in values:
			return self.next()
		return None

	def expect(self, *values):
		token = self.next()
		if token not in values:
			raise SystemExit('Expected %s but found "%s" near: %s' % (values, token, ' '.join(self.tokens[max(0, self.pos - 12):self.pos + 5])))
		return token

	def expression(self, default='0'):
		"""Parses a combination of flags. A flag which is preceded by NOT is removed from the default value."""
		included = [default]
		excluded = []
		while True:
			negate = self.accept('NOT') is not None
			sign = self.accept('-') or ''
			(excluded if negate else included).append(sign + self.next())
			if not self.accept('|'):
				break
		result = '(' + ' | '.join('(%s)' % entry for entry in included) + ')'
		for entry in excluded:
			result += ' & ~(%s)' % entry
		return result

	def number(self):
		sign = self.accept('-') or ''
		return sign + self.next()

	def skip_block(self):
		while self.peek() not in ('BEGIN', '{'):
			self.next()
		depth = 0
		while True:
			token = self.next()
			if token in ('BEGIN', '{'):
				depth += 1
			elif token in ('END', '}'):
				depth -= 1
				if depth == 0:
					return

	def parse(self):
		while self.peek() is not None:
			name = self.next()
			if name == 'LANGUAGE':
				self.next(), self.expect(','), self.next()
				continue
			if name == 'STRINGTABLE':
				self.skip_block()
				continue
			kind = self.next()
			if kind in ('DIALOGEX', 'DIALOG'):
				self.parse_dialog(name)
			elif kind == 'ICON':
				self.icons.append((name, decode_string(self.next())))
			elif kind == 'MENU':
				self.parse_menu(name)
			elif kind == 'ACCELERATORS':
				self.parse_accelerators(name)
			elif kind == 'VERSIONINFO':
				self.parse_version()
			elif kind in IGNORED_BLOCKS:
				self.skip_block()
			else:
				raise SystemExit('Unsupported resource type "%s" for "%s"' % (kind, name))

	def coordinates(self):
		values = [self.number()]
		for _ in range(3):
			self.expect(',')
			values.append(self.number())
		return values

	def parse_dialog(self, name):
		dialog = {'name': name, 'rect': self.coordinates(), 'style': '0', 'exstyle': '0', 'caption': '', 'size': '8', 'font': 'MS Shell Dlg', 'items': []}
		while not self.accept('BEGIN', '{'):
			option = self.next()
			if option == 'STYLE':
				dialog['style'] = self.expression()
			elif option == 'EXSTYLE':
				dialog['exstyle'] = self.expression()
			elif option == 'CAPTION':
				dialog['caption'] = decode_string(self.next())
			elif option == 'FONT':
				dialog['size'] = self.next()
				self.expect(',')
				dialog['font'] = decode_string(self.next())
				while self.accept(','):
					self.next()
			else:
				raise SystemExit('Unsupported dialog option "%s" in "%s"' % (option, name))
		while not self.accept('END', '}'):
			dialog['items'].append(self.parse_control())
		self.dialogs.append(dialog)

	def text(self):
		token = self.next()
		return decode_string(token) if '"' in token else ''

	def parse_control(self):
		statement = self.next()
		base = 'WS_CHILD | WS_VISIBLE'
		if statement == 'CONTROL':
			text = self.text()
			self.expect(',')
			control_id = self.number()
			self.expect(',')
			class_name = decode_string(self.next())
			self.expect(',')
			style = self.expression(base)
			self.expect(',')
			rect = self.coordinates()
			exstyle = self.expression() if self.accept(',') else '0'
			return (class_name, text, control_id, style, exstyle, rect)
		if statement not in CONTROLS:
			raise SystemExit('Unsupported dialog control "%s"' % statement)
		class_name, default_style, has_text = CONTROLS[statement]
		text = ''
		if has_text:
			text = self.text()
			self.expect(',')
		control_id = self.number()
		self.expect(',')
		rect = self.coordinates()
		default = base + ' | ' + default_style
		style = '(%s)' % default
		exstyle = '0'
		if self.accept(','):
			# An entry can be omitted by providing nothing between the separators
			if self.peek() != ',':
				style = self.expression(default)
			if self.accept(','):
				exstyle = self.expression()
		return (class_name, text, control_id, style, exstyle, rect)

	def parse_menu(self, name):
		items = []
		self.parse_menu_items(items, 0)
		self.menus.append((name, items))

	def parse_menu_items(self, items, depth):
		self.expect('BEGIN', '{')
		while not self.accept('END', '}'):
			statement = self.expect('POPUP', 'MENUITEM')
			if self.accept('SEPARATOR'):
				items.append((depth, None, '0', False, '0'))
				continue
			text = decode_string(self.next())
			item_id = '0'
			if statement == 'MENUITEM':
				self.expect(',')
				item_id = self.next()
			state = ['0']
			while self.accept(','):
				state.append({'CHECKED': 'MFS_CHECKED', 'GRAYED': 'MFS_GRAYED', 'INACTIVE': 'MFS_GRAYED'}.get(self.next(), '0'))
			items.append((depth, text, item_id, statement == 'POPUP', ' | '.join(state)))
			if statement == 'POPUP':
				self.parse_menu_items(items, depth + 1)

	def parse_accelerators(self, name):
		self.expect('BEGIN', '{')
		while not self.accept('END', '}'):
			key = self.next()
			if '"' in key:
				key = str(ord(decode_string(key)))
			self.expect(',')
			command = self.next()
			flags = set()
			while self.accept(','):
				flags.add(self.next())
			if 'VIRTKEY' not in flags:
				raise SystemExit('Only virtual key accelerators are supported')
			self.accelerators.append((name, key, command, 'SHIFT' in flags, 'CONTROL' in flags, 'ALT' in flags))

	def parse_version(self):
		while self.peek() not in ('BEGIN', '{'):
			self.next()
		depth = 0
		while True:
			token = self.next()
			if token in ('BEGIN', '{'):
				depth += 1
			elif token in ('END', '}'):
				depth -= 1
				if depth == 0:
					return
			elif token == 'VALUE':
				name = decode_string(self.next())
				self.expect(',')
				if '"' in self.peek():
					self.version_strings.append((name, decode_string(self.next())))


def main():
	source_path, output_path = sys.argv[1:3]
	dependencies = [os.path.abspath(source_path)]
	directory = os.path.dirname(os.path.abspath(source_path))
	with open(source_path, 'rb') as source:
		data = source.read()
	if data[:2] in (b'\xff\xfe', b'\xfe\xff'):
		text = data.decode('utf-16')
	elif data[:3] == b'\xef\xbb\xbf':
		text = data.decode('utf-8-sig')
	else:
		text = data.decode('cp1252')
	parser = Parser(tokenize(preprocess(text)), directory)
	parser.parse()

	out = ['// Generated from %s by rc2cpp.py. Do not edit.' % os.path.basename(source_path),
		'#include "Win32CompatResources.h"',
		'#include "CommCtrl.h"',
		'#include "%s"' % os.path.join(directory, 'resource.h').replace('\\', '/'),
		'#ifndef IDC_STATIC', '#define IDC_STATIC (-1)', '#endif', '']
	flag = lambda value: 'true' if value else 'false'

	def table(type_name, name, rows):
		if rows:
			out.append('static const %s %s[] = {' % (type_name, name))
			out.extend('\t{%s},' % ', '.join(row) for row in rows)
			out.append('};')

	dialogs = []
	for index, dialog in enumerate(parser.dialogs):
		items_name = 'dialogItems%d' % index
		table('Win32DialogItemResource', items_name, [['L"%s"' % c, cpp_string(t), i, s, e] + r for c, t, i, s, e, r in dialog['items']])
		dialogs.append([dialog['name'], cpp_string(dialog['caption']), dialog['style'], dialog['exstyle']] + dialog['rect']
			+ [dialog['size'], cpp_string(dialog['font']), items_name if dialog['items'] else 'nullptr', str(len(dialog['items']))])
	table('Win32DialogResource', 'dialogs', dialogs)

	icons = []
	for index, (name, path) in enumerate(parser.icons):
		icon_path = os.path.join(directory, path.replace('\\', '/'))
		dependencies.append(icon_path)
		with open(icon_path, 'rb') as icon:
			content = icon.read()
		out.append('static const unsigned char iconData%d[] = {%s};' % (index, ','.join(map(str, content))))
		icons.append([name, 'iconData%d' % index, str(len(content))])
	table('Win32DataResource', 'icons', icons)

	menus = []
	for index, (name, items) in enumerate(parser.menus):
		table('Win32MenuItemResource', 'menuItems%d' % index, [[str(d), 'nullptr' if t is None else cpp_string(t), i, flag(p), s] for d, t, i, p, s in items])
		menus.append([name, 'menuItems%d' % index, str(len(items))])
	table('Win32MenuResource', 'menus', menus)
	table('Win32AcceleratorResource', 'accelerators', [[t, k, c, flag(s), flag(l), flag(a)] for t, k, c, s, l, a in parser.accelerators])
	table('Win32VersionStringResource', 'versionStrings', [[cpp_string(n), cpp_string(v)] for n, v in parser.version_strings])

	entries = []
	for name, rows in (('dialogs', dialogs), ('icons', icons), ('menus', menus), ('accelerators', parser.accelerators), ('versionStrings', parser.version_strings)):
		entries.append('%s, %d' % (name if rows else 'nullptr', len(rows)))
	out += ['static const Win32ResourceTable resourceTable = {%s};' % ', '.join(entries), '',
		'extern "C" const char __dso_handle;',
		'__attribute__((constructor)) static void RegisterResources()', '{',
		'\tWin32CompatRegisterResources(&__dso_handle, &resourceTable);', '}', '']
	with open(output_path, 'w', encoding='utf-8') as output:
		output.write('\n'.join(out))
	if len(sys.argv) > 3:
		escape = lambda path: path.replace(' ', '\\ ')
		with open(sys.argv[3], 'w', encoding='utf-8') as output:
			output.write('%s: %s\n' % (escape(output_path), ' '.join(map(escape, dependencies))))


if __name__ == '__main__':
	main()
