// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/// Shepherds open flutter/flutter pull requests that the current user has
/// approved. See the SKILL.md next to this directory for the full workflow.
///
/// Every mutating subcommand is recorded in a per-run log so that `report`
/// can show exactly what was done.
library;

import 'dart:async';
import 'dart:convert';
import 'dart:io';

const String kOwner = 'flutter';
const String kRepo = 'flutter';
const String kSlug = '$kOwner/$kRepo';
const String kBaseBranch = 'master';
const String kCicdLabel = 'CICD';
const String kAutosubmitLabel = 'autosubmit';
const String kConflictComment = 'Please resolve the merge conflicts.';

/// Matches any comment of the user's that asks about conflicts, whether
/// posted by this script or written by hand (e.g. "Can you fix the conflicts?").
final RegExp kConflictMention = RegExp(r'\bconflict', caseSensitive: false);
const int kStaleBaseDays = 7;
const String kDashboard = 'https://flutter-dashboard.appspot.com';
const String kBuildbucket = 'https://cr-buildbucket.appspot.com';

/// Workflows that only react to label/close events and skip their jobs unless
/// a specific label is applied. GitHub still asks for approval to run them on
/// first-time contributor PRs, but approving them never matters.
const Set<String> kIgnoredApprovalWorkflows = <String>{
  '.github/workflows/cp-trigger.yml',
  '.github/workflows/revert-trigger.yml',
  '.github/workflows/delete-bot-branches-trigger.yml',
};

const String kUsage =
    '''
Usage: dart canonical_pr_lander.dart <command> [options]

Commands:
  start [--dry-run] [--user LOGIN]   Begin a new run (required before other commands).
  collect [--pr N]...                Gather facts and recommendations for approved PRs.
  show --pr N [--interdiff]          Print the stored facts (or full interdiff) for a PR.
  log --url URL [--lines N] [--grep REGEX [--context N]]
                                     Print the tail of (or matches in) a LUCI/HTTP log.
  reapprove --pr N --reason TEXT     Approve (if needed) and re-attach labels per policy.
  rebase --pr N --reason TEXT        Rebase onto $kBaseBranch, then re-approve/re-label per policy.
  add-label --pr N --label NAME --reason TEXT [--force]
  rerun --pr N --run-id ID --reason TEXT
                                     Re-run failed jobs of a GitHub Actions workflow run.
  comment-conflicts --pr N           Ask the author to resolve merge conflicts (only once;
                                     flags the PR if you already asked).
  flag --pr N --kind KIND --reason TEXT
                                     Add the PR to the "needs your attention" list.
                                     KIND: review | ci | autosubmit | manual-rerun |
                                           workflow-approval | conflicts | other
  note --pr N --text TEXT            Add an informational note to the report.
  report                             Print the report for the current run.

Environment:
  PR_LANDER_STATE_DIR  Overrides the state directory
                      (default: \$XDG_STATE_HOME/canonical_pr_lander or
                      ~/.local/state/canonical_pr_lander).
''';

Future<void> main(List<String> arguments) async {
  if (arguments.isEmpty || arguments.contains('--help') || arguments.contains('-h')) {
    stdout.write(kUsage);
    return;
  }
  final args = Args.parse(arguments.sublist(1));
  try {
    switch (arguments.first) {
      case 'start':
        await cmdStart(args);
      case 'collect':
        await cmdCollect(args);
      case 'show':
        await cmdShow(args);
      case 'log':
        await cmdLog(args);
      case 'reapprove':
        await cmdReapprove(args);
      case 'rebase':
        await cmdRebase(args);
      case 'add-label':
        await cmdAddLabel(args);
      case 'rerun':
        await cmdRerun(args);
      case 'comment-conflicts':
        await cmdCommentConflicts(args);
      case 'flag':
        await cmdFlag(args);
      case 'note':
        await cmdNote(args);
      case 'report':
        await cmdReport(args);
      default:
        stderr.writeln('Unknown command: ${arguments.first}\n');
        stderr.write(kUsage);
        exitCode = 64;
    }
  } on UsageException catch (e) {
    stderr.writeln('Error: ${e.message}');
    exitCode = 64;
  } on CommandException catch (e) {
    stderr.writeln(e);
    exitCode = 1;
  }
}

// ---------------------------------------------------------------------------
// Argument parsing
// ---------------------------------------------------------------------------

class UsageException implements Exception {
  UsageException(this.message);
  final String message;
}

class Args {
  Args._(this._values, this._flags);

  factory Args.parse(List<String> argv) {
    final values = <String, List<String>>{};
    final flags = <String>{};
    for (var i = 0; i < argv.length; i++) {
      final String arg = argv[i];
      if (!arg.startsWith('--')) {
        throw UsageException('Unexpected argument: $arg');
      }
      String name = arg.substring(2);
      String? value;
      final int eq = name.indexOf('=');
      if (eq != -1) {
        value = name.substring(eq + 1);
        name = name.substring(0, eq);
      } else if (i + 1 < argv.length && !argv[i + 1].startsWith('--')) {
        value = argv[++i];
      }
      if (value == null) {
        flags.add(name);
      } else {
        values.putIfAbsent(name, () => <String>[]).add(value);
      }
    }
    return Args._(values, flags);
  }

  final Map<String, List<String>> _values;
  final Set<String> _flags;

  bool flag(String name) => _flags.contains(name);
  String? option(String name) => _values[name]?.last;
  List<String> multi(String name) => _values[name] ?? const <String>[];

  String require(String name) {
    final String? value = option(name);
    if (value == null || value.trim().isEmpty) {
      throw UsageException('Missing required option --$name');
    }
    return value;
  }

  int requireInt(String name) {
    final int? value = int.tryParse(require(name).replaceFirst('#', ''));
    if (value == null) {
      throw UsageException('--$name must be an integer');
    }
    return value;
  }
}

// ---------------------------------------------------------------------------
// Process / HTTP helpers
// ---------------------------------------------------------------------------

class CommandException implements Exception {
  CommandException(this.command, this.exitCode, this.stdout, this.stderr);
  final List<String> command;
  final int exitCode;
  final String stdout;
  final String stderr;

  @override
  String toString() =>
      'Command failed ($exitCode): ${command.join(' ')}\n${stderr.trim()}\n${stdout.trim()}'.trim();
}

Future<String> gh(List<String> args, {bool allowFailure = false}) async {
  final ProcessResult result = await Process.run('gh', args);
  final out = result.stdout as String;
  if (result.exitCode != 0 && !allowFailure) {
    throw CommandException(<String>['gh', ...args], result.exitCode, out, result.stderr as String);
  }
  return out;
}

Future<Object?> ghJson(List<String> args) async => jsonDecode(await gh(args));

Future<Map<String, Object?>> graphql(String query, Map<String, Object?> variables) async {
  final args = <String>['api', 'graphql', '-f', 'query=$query'];
  variables.forEach((String key, Object? value) {
    if (value == null) {
      return;
    }
    if (value is int || value is bool) {
      args.addAll(<String>['-F', '$key=$value']);
    } else {
      args.addAll(<String>['-f', '$key=$value']);
    }
  });
  final ProcessResult result = await Process.run('gh', args);
  final out = result.stdout as String;
  Object? decoded;
  try {
    decoded = jsonDecode(out);
  } on FormatException {
    decoded = null;
  }
  if (result.exitCode != 0 || decoded is! Map<String, Object?> || decoded['errors'] != null) {
    throw CommandException(
      <String>['gh', 'api', 'graphql', '...'],
      result.exitCode,
      out,
      result.stderr as String,
    );
  }
  return decoded['data']! as Map<String, Object?>;
}

final HttpClient _http = HttpClient()..connectionTimeout = const Duration(seconds: 20);

/// Performs an HTTP request, returning `null` on any non-2xx response or error.
Future<String?> httpText(Uri uri, {String method = 'GET', Object? jsonBody}) async {
  try {
    final HttpClientRequest request = await _http.openUrl(method, uri);
    // pRPC servers answer in binary protobuf unless JSON is the only accepted type.
    request.headers.set(HttpHeaders.acceptHeader, jsonBody != null ? 'application/json' : '*/*');
    if (jsonBody != null) {
      request.headers.contentType = ContentType.json;
      request.write(jsonEncode(jsonBody));
    }
    final HttpClientResponse response = await request.close().timeout(const Duration(seconds: 60));
    final String body = await response.transform(utf8.decoder).join();
    if (response.statusCode < 200 || response.statusCode >= 300) {
      return null;
    }
    return body;
  } on Object {
    return null;
  }
}

Future<Object?> httpJson(Uri uri, {String method = 'GET', Object? jsonBody}) async {
  String? body = await httpText(uri, method: method, jsonBody: jsonBody);
  if (body == null) {
    return null;
  }
  // pRPC responses are prefixed with an XSSI guard.
  if (body.startsWith(")]}'")) {
    body = body.substring(body.indexOf('\n') + 1);
  }
  try {
    return jsonDecode(body);
  } on FormatException {
    return null;
  }
}

/// Runs [tasks] with at most [concurrency] in flight, preserving order.
Future<List<T>> pool<T>(List<Future<T> Function()> tasks, {int concurrency = 6}) async {
  final results = List<T?>.filled(tasks.length, null);
  var next = 0;
  Future<void> worker() async {
    while (next < tasks.length) {
      final int index = next++;
      results[index] = await tasks[index]();
    }
  }

  await Future.wait(<Future<void>>[
    for (int i = 0; i < concurrency && i < tasks.length; i++) worker(),
  ]);
  return results.cast<T>();
}

Future<void> sleep(int seconds) => Future<void>.delayed(Duration(seconds: seconds));

// ---------------------------------------------------------------------------
// JSON access helpers
// ---------------------------------------------------------------------------

Object? at(Object? json, String path) {
  var current = json;
  for (final String key in path.split('.')) {
    if (current is Map<String, Object?>) {
      current = current[key];
    } else if (current is List<Object?> && int.tryParse(key) != null) {
      final int index = int.parse(key);
      current = index < current.length ? current[index] : null;
    } else {
      return null;
    }
  }
  return current;
}

String? str(Object? json, String path) {
  final Object? value = at(json, path);
  return value?.toString();
}

List<Object?> list(Object? json, String path) {
  final Object? value = at(json, path);
  return value is List<Object?> ? value : const <Object?>[];
}

DateTime? date(Object? json, String path) {
  final String? value = str(json, path);
  return value == null ? null : DateTime.tryParse(value);
}

// ---------------------------------------------------------------------------
// Run state
// ---------------------------------------------------------------------------

Directory stateDir() {
  final Map<String, String> env = Platform.environment;
  final String? override = env['PR_LANDER_STATE_DIR'];
  if (override != null && override.isNotEmpty) {
    return Directory(override);
  }
  final String? xdg = env['XDG_STATE_HOME'];
  final String base = (xdg != null && xdg.isNotEmpty)
      ? xdg
      : '${env['HOME'] ?? env['USERPROFILE'] ?? '.'}${Platform.pathSeparator}.local${Platform.pathSeparator}state';
  return Directory('$base${Platform.pathSeparator}canonical_pr_lander');
}

class Run {
  Run(this.dir, this.meta);

  static Future<Run> current() async {
    final pointer = File('${stateDir().path}/latest');
    if (!pointer.existsSync()) {
      throw UsageException('No run in progress. Run `start` first.');
    }
    final dir = Directory(pointer.readAsStringSync().trim());
    final metaFile = File('${dir.path}/meta.json');
    if (!metaFile.existsSync()) {
      throw UsageException('Run directory ${dir.path} is missing meta.json. Run `start` again.');
    }
    return Run(dir, jsonDecode(metaFile.readAsStringSync()) as Map<String, Object?>);
  }

  final Directory dir;
  final Map<String, Object?> meta;

  bool get dryRun => meta['dryRun'] == true;
  String get user => meta['user']! as String;
  File get snapshotFile => File('${dir.path}/snapshot.json');

  Map<String, Object?> loadSnapshot() {
    if (!snapshotFile.existsSync()) {
      return <String, Object?>{'prs': <Object?>[]};
    }
    return jsonDecode(snapshotFile.readAsStringSync()) as Map<String, Object?>;
  }

  Map<String, Object?>? snapshotFor(int pr) {
    for (final Object? entry in list(loadSnapshot(), 'prs')) {
      if (at(entry, 'number') == pr) {
        return entry! as Map<String, Object?>;
      }
    }
    return null;
  }

  void upsertSnapshot(Map<String, Object?> facts) {
    final Map<String, Object?> snapshot = loadSnapshot();
    final prs = List<Object?>.of(list(snapshot, 'prs'));
    prs.removeWhere((Object? e) => at(e, 'number') == facts['number']);
    prs.add(facts);
    prs.sort(
      (Object? a, Object? b) => (at(b, 'number')! as int).compareTo(at(a, 'number')! as int),
    );
    snapshot['prs'] = prs;
    snapshotFile.writeAsStringSync(const JsonEncoder.withIndent('  ').convert(snapshot));
  }

  List<Map<String, Object?>> readLog(String name) {
    final file = File('${dir.path}/$name.jsonl');
    if (!file.existsSync()) {
      return <Map<String, Object?>>[];
    }
    return <Map<String, Object?>>[
      for (final String line in file.readAsLinesSync())
        if (line.trim().isNotEmpty) jsonDecode(line) as Map<String, Object?>,
    ];
  }

  void appendLog(String name, Map<String, Object?> entry) {
    entry['time'] = DateTime.now().toIso8601String();
    File('${dir.path}/$name.jsonl')
        .writeAsStringSync('${jsonEncode(entry)}\n', mode: FileMode.append);
  }

  void action(int pr, String action, String details, {String? url}) {
    appendLog('actions', <String, Object?>{
      'pr': pr,
      'action': action,
      'details': details,
      'url': ?url,
      'dryRun': dryRun,
    });
    stdout.writeln('${dryRun ? '[dry run] ' : ''}$action on #$pr: $details');
  }

  void flag(int pr, String kind, String reason) {
    final bool duplicate = readLog(
      'flags',
    ).any((Map<String, Object?> f) => f['pr'] == pr && f['kind'] == kind && f['reason'] == reason);
    if (!duplicate) {
      appendLog('flags', <String, Object?>{'pr': pr, 'kind': kind, 'reason': reason});
    }
    stdout.writeln('Flagged #$pr [$kind]: $reason');
  }

  void note(int pr, String text) {
    final bool duplicate = readLog('notes')
        .any((Map<String, Object?> n) => n['pr'] == pr && n['text'] == text);
    if (!duplicate) {
      appendLog('notes', <String, Object?>{'pr': pr, 'text': text});
    }
    stdout.writeln('Noted #$pr: $text');
  }
}

// ---------------------------------------------------------------------------
// Fact collection
// ---------------------------------------------------------------------------

const String kPrQuery = r'''
query($number: Int!, $cursor: String) {
  repository(owner: "flutter", name: "flutter") {
    pullRequest(number: $number) {
      id number title url isDraft state mergeable mergeStateStatus maintainerCanModify
      authorAssociation
      author { login }
      headRefOid headRefName baseRefName
      headRepository { nameWithOwner }
      labels(first: 50) { nodes { name } }
      reviews(last: 100) {
        nodes { databaseId url state submittedAt authorAssociation author { login } commit { oid } }
      }
      recent: commits(last: 30) {
        nodes { commit { oid committedDate messageHeadline parents { totalCount } author { user { login } name } } }
      }
      head: commits(last: 1) {
        nodes { commit { oid committedDate statusCheckRollup { state contexts(first: 100) { nodes {
          __typename
          ... on CheckRun {
            databaseId name status conclusion detailsUrl
            checkSuite { app { slug } workflowRun { databaseId } }
          }
          ... on StatusContext { context state targetUrl description }
        } } } } }
      }
      timelineItems(first: 100, after: $cursor, itemTypes: [REVIEW_DISMISSED_EVENT, LABELED_EVENT, UNLABELED_EVENT, HEAD_REF_FORCE_PUSHED_EVENT, ISSUE_COMMENT]) {
        pageInfo { hasNextPage endCursor }
        nodes {
          __typename
          ... on ReviewDismissedEvent {
            createdAt dismissalMessage previousReviewState
            actor { __typename login }
            review { databaseId author { login } }
            pullRequestCommit { commit { oid } }
          }
          ... on LabeledEvent { createdAt actor { __typename login } label { name } }
          ... on UnlabeledEvent { createdAt actor { __typename login } label { name } }
          ... on HeadRefForcePushedEvent { createdAt actor { login } afterCommit { oid } }
          ... on IssueComment { createdAt body url author { login } }
        }
      }
    }
  }
}
''';

Future<Map<String, Object?>> fetchPr(int number) async {
  Map<String, Object?>? pr;
  final timeline = <Object?>[];
  String? cursor;
  for (var page = 0; page < 20; page++) {
    final Map<String, Object?> data = await graphql(kPrQuery, <String, Object?>{
      'number': number,
      'cursor': cursor,
    });
    final current = at(data, 'repository.pullRequest')! as Map<String, Object?>;
    pr ??= current;
    timeline.addAll(list(current, 'timelineItems.nodes'));
    if (at(current, 'timelineItems.pageInfo.hasNextPage') != true) {
      break;
    }
    cursor = str(current, 'timelineItems.pageInfo.endCursor');
  }
  pr!['timeline'] = timeline;
  pr.remove('timelineItems');
  // GitHub computes mergeability lazily; poll briefly if unknown.
  for (var attempt = 0; attempt < 4 && pr['mergeable'] == 'UNKNOWN'; attempt++) {
    await sleep(3);
    final Map<String, Object?> data = await graphql(
      r'query($n: Int!) { repository(owner: "flutter", name: "flutter") { pullRequest(number: $n) { mergeable mergeStateStatus } } }',
      <String, Object?>{'n': number},
    );
    pr['mergeable'] = at(data, 'repository.pullRequest.mergeable');
    pr['mergeStateStatus'] = at(data, 'repository.pullRequest.mergeStateStatus');
  }
  return pr;
}

Future<List<int>> searchApprovedPrNumbers(String user) async {
  final String out = await gh(<String>[
    'api',
    '-X',
    'GET',
    'search/issues',
    '--paginate',
    '-f',
    'q=repo:$kSlug is:pr is:open reviewed-by:$user -author:$user',
    '-f',
    'per_page=100',
    '--jq',
    '.items[].number',
  ]);
  return <int>[
    for (final String line in const LineSplitter().convert(out))
      if (int.tryParse(line.trim()) != null) int.parse(line.trim()),
  ];
}

/// Returns `{merge_base, merge_base_date, behind_by, ahead_by, files: [...]}`
/// for `master...sha`, or `null` if the comparison is unavailable.
Future<Map<String, Object?>?> compareWithBase(String sha) async {
  const jq =
      '{merge_base: .merge_base_commit.sha, merge_base_date: .merge_base_commit.commit.committer.date, '
      'behind_by: .behind_by, ahead_by: .ahead_by, '
      'files: [(.files // [])[] | {filename, status, additions, deletions, patch}]}';
  try {
    final Object? result = await ghJson(<String>[
      'api',
      'repos/$kSlug/compare/$kBaseBranch...$sha',
      '--jq',
      jq,
    ]);
    return result as Map<String, Object?>?;
  } on CommandException {
    return null;
  }
}

bool isBot(Object? actor) {
  final String? login = str(actor, 'login');
  return str(actor, '__typename') == 'Bot' || (login?.endsWith('[bot]') ?? false);
}

String loginOf(Object? actor) => str(actor, 'login') ?? 'ghost';

/// Analyzes the current user's reviews on the PR.
Map<String, Object?> analyzeApproval(Map<String, Object?> pr, String user) {
  final List<Object?> timeline = list(pr, 'timeline');
  final dismissals = <int, Object?>{
    for (final Object? e in timeline)
      if (str(e, '__typename') == 'ReviewDismissedEvent' && at(e, 'review.databaseId') is int)
        at(e, 'review.databaseId')! as int: e,
  };
  final List<Object?> mine =
      list(pr, 'reviews.nodes').where((Object? r) => str(r, 'author.login') == user).toList()..sort(
        (Object? a, Object? b) =>
            (str(a, 'submittedAt') ?? '').compareTo(str(b, 'submittedAt') ?? ''),
      );

  String originalState(Object? review) {
    final String state = str(review, 'state') ?? '';
    if (state != 'DISMISSED') {
      return state;
    }
    // Stale-approval dismissal only applies to approvals, so assume APPROVED
    // if the dismissal event fell outside the fetched timeline.
    return str(dismissals[at(review, 'databaseId')], 'previousReviewState') ?? 'APPROVED';
  }

  final bool everApproved = mine.any((Object? r) => originalState(r) == 'APPROVED');
  final List<Object?> decisive = mine
      .where(
        (Object? r) =>
            <String>{'APPROVED', 'CHANGES_REQUESTED', 'DISMISSED'}.contains(str(r, 'state')),
      )
      .toList();
  if (!everApproved || decisive.isEmpty) {
    return <String, Object?>{'status': 'never'};
  }
  final Object? latest = decisive.last;
  final String state = str(latest, 'state')!;
  final result = <String, Object?>{
    'reviewUrl': str(latest, 'url'),
    'reviewedCommit': str(latest, 'commit.oid'),
    'submittedAt': str(latest, 'submittedAt'),
  };
  if (state == 'APPROVED') {
    result['status'] = 'active';
  } else if (state == 'CHANGES_REQUESTED' || originalState(latest) == 'CHANGES_REQUESTED') {
    result['status'] = 'changes_requested';
  } else {
    result['status'] = 'dismissed';
    final Object? event = dismissals[at(latest, 'databaseId')];
    final String? message = str(event, 'dismissalMessage');
    result['dismissal'] = <String, Object?>{
      'by': event == null ? null : loginOf(at(event, 'actor')),
      'at': str(event, 'createdAt'),
      'message': message,
      'commit': str(event, 'pullRequestCommit.commit.oid'),
      'manual': message != null && message.trim().isNotEmpty,
    };
    final DateTime? approvedAt = date(latest, 'submittedAt');
    result['commitsSinceApproval'] = <Object?>[
      for (final Object? c in list(pr, 'recent.nodes'))
        if (approvedAt != null && (date(c, 'commit.committedDate')?.isAfter(approvedAt) ?? false))
          <String, Object?>{
            'oid': str(c, 'commit.oid')?.substring(0, 10),
            'headline': str(c, 'commit.messageHeadline'),
            'author': str(c, 'commit.author.user.login') ?? str(c, 'commit.author.name'),
            'merge': ((at(c, 'commit.parents.totalCount') as int?) ?? 1) > 1,
          },
    ];
    result['forcePushesSinceApproval'] = <Object?>[
      for (final Object? e in timeline)
        if (str(e, '__typename') == 'HeadRefForcePushedEvent' &&
            approvedAt != null &&
            (date(e, 'createdAt')?.isAfter(approvedAt) ?? false))
          <String, Object?>{'by': loginOf(at(e, 'actor')), 'at': str(e, 'createdAt')},
    ];
  }
  return result;
}

/// Decides whether autosubmit may be re-attached to the PR.
Map<String, Object?> analyzeAutosubmit(Map<String, Object?> pr, Map<String, Object?> approvals) {
  final Set<String> labels = labelSet(pr);
  final List<Object?> events = list(pr, 'timeline')
      .where(
        (Object? e) =>
            <String>{'LabeledEvent', 'UnlabeledEvent'}.contains(str(e, '__typename')) &&
            str(e, 'label.name') == kAutosubmitLabel,
      )
      .toList();
  final Object? lastRemoval = events.lastWhere(
    (Object? e) => str(e, '__typename') == 'UnlabeledEvent',
    orElse: () => null,
  );
  final Object? lastAdd = events.lastWhere(
    (Object? e) => str(e, '__typename') == 'LabeledEvent',
    orElse: () => null,
  );
  final Object? lastBotComment = list(pr, 'timeline').lastWhere(
    (Object? e) =>
        str(e, '__typename') == 'IssueComment' && str(e, 'author.login') == 'auto-submit',
    orElse: () => null,
  );
  String policy;
  String why;
  if (labels.contains(kAutosubmitLabel)) {
    policy = 'present';
    why = 'autosubmit is currently applied';
  } else if (lastRemoval == null) {
    policy = 'never';
    why = 'autosubmit was never applied to this PR';
  } else if (isBot(at(lastRemoval, 'actor'))) {
    policy = 'readd';
    why =
        'autosubmit was previously applied (added by @${loginOf(at(lastAdd, 'actor'))}) '
        'and removed by @${loginOf(at(lastRemoval, 'actor'))}';
  } else {
    policy = 'removed_by_human';
    why =
        'autosubmit was removed by @${loginOf(at(lastRemoval, 'actor'))} '
        'on ${str(lastRemoval, 'createdAt')}';
  }
  if (policy == 'readd' &&
      approvals['needsTwo'] == true &&
      (approvals['memberApprovals']! as int) < 2) {
    policy = 'blocked_needs_second_approval';
    why =
        '$why, but this third-party PR has only ${approvals['memberApprovals']} team approval(s) '
        'and the auto-submit bot requires 2';
  }
  return <String, Object?>{
    'policy': policy,
    'why': why,
    'lastBotComment': lastBotComment == null
        ? null
        : <String, Object?>{
            'at': str(lastBotComment, 'createdAt'),
            'url': str(lastBotComment, 'url'),
            'body': truncate(str(lastBotComment, 'body') ?? '', 600),
          },
  };
}

Map<String, Object?> analyzeApprovals(Map<String, Object?> pr) {
  final latestByAuthor = <String, String>{};
  final associationByAuthor = <String, String>{};
  final reviews = List<Object?>.of(list(pr, 'reviews.nodes'))
    ..sort(
      (Object? a, Object? b) =>
          (str(a, 'submittedAt') ?? '').compareTo(str(b, 'submittedAt') ?? ''),
    );
  for (final r in reviews) {
    final String state = str(r, 'state') ?? '';
    final String? login = str(r, 'author.login');
    if (login == null || state == 'COMMENTED' || state == 'PENDING') {
      continue;
    }
    latestByAuthor[login] = state;
    associationByAuthor[login] = str(r, 'authorAssociation') ?? '';
  }
  final approvers = <String>[
    for (final MapEntry<String, String> e in latestByAuthor.entries)
      if (e.value == 'APPROVED') e.key,
  ];
  final int memberApprovals = approvers
      .where((String a) => <String>{'MEMBER', 'OWNER'}.contains(associationByAuthor[a]))
      .length;
  final changesRequested = <String>[
    for (final MapEntry<String, String> e in latestByAuthor.entries)
      if (e.value == 'CHANGES_REQUESTED') e.key,
  ];
  return <String, Object?>{
    'approvers': approvers,
    'memberApprovals': memberApprovals,
    'changesRequestedBy': changesRequested,
    'needsTwo': !<String>{'MEMBER', 'OWNER'}.contains(str(pr, 'authorAssociation')),
  };
}

Set<String> labelSet(Map<String, Object?> pr) => <String>{
  for (final Object? l in list(pr, 'labels.nodes')) ?str(l, 'name'),
};

// ---------------------------------------------------------------------------
// Interdiff (what changed in the PR's own diff since the approval)
// ---------------------------------------------------------------------------

Map<String, List<String>?> changedLinesByFile(Map<String, Object?> compare) {
  final result = <String, List<String>?>{};
  for (final Object? file in list(compare, 'files')) {
    final String name = str(file, 'filename')!;
    final String? patch = str(file, 'patch');
    if (patch == null) {
      // Binary or too large; GitHub omits the patch.
      result[name] = null;
      continue;
    }
    result[name] = <String>[
      for (final String line in const LineSplitter().convert(patch))
        if (line.startsWith('+') || line.startsWith('-')) line.trimRight(),
    ];
  }
  return result;
}

/// Returns the elements of [a] not matched in [b] (multiset difference).
List<String> multisetMinus(List<String> a, List<String> b) {
  final counts = <String, int>{};
  for (final x in b) {
    counts[x] = (counts[x] ?? 0) + 1;
  }
  final out = <String>[];
  for (final x in a) {
    final int c = counts[x] ?? 0;
    if (c > 0) {
      counts[x] = c - 1;
    } else {
      out.add(x);
    }
  }
  return out;
}

String _stripWs(String line) => line.replaceAll(RegExp(r'\s+'), '');

bool _isTestPath(String path) =>
    path.contains('/test/') ||
    path.contains('/testing/') ||
    path.contains('_test.') ||
    path.contains('_unittests.') ||
    path.contains('/integration_test/');

bool _isCommentOrBlank(String line) {
  final String content = line.substring(1).trim();
  return content.isEmpty ||
      content.startsWith('//') ||
      content.startsWith('/*') ||
      content.startsWith('*') ||
      content.startsWith('#');
}

Map<String, Object?> computeInterdiff(Map<String, Object?>? approved, Map<String, Object?>? head) {
  if (approved == null || head == null) {
    return <String, Object?>{
      'classification': 'unavailable',
      'explanation':
          'Could not compare the approved commit with the current head '
          '(the approved commit may have been garbage collected after a force push).',
    };
  }
  if (list(approved, 'files').length >= 300 || list(head, 'files').length >= 300) {
    return <String, Object?>{
      'classification': 'unavailable',
      'explanation': 'The PR touches 300+ files; GitHub truncates the comparison.',
    };
  }
  final Map<String, List<String>?> before = changedLinesByFile(approved);
  final Map<String, List<String>?> after = changedLinesByFile(head);
  final files = <Map<String, Object?>>[];
  var whitespaceOnly = true;
  var commentOnly = true;
  final unknownFiles = <String>[];
  for (final String name in <String>{...before.keys, ...after.keys}.toList()..sort()) {
    final bool inBefore = before.containsKey(name);
    final bool inAfter = after.containsKey(name);
    final List<String>? b = before[name];
    final List<String>? a = after[name];
    if (inBefore && inAfter && (b == null || a == null)) {
      unknownFiles.add(name);
      continue;
    }
    final List<String> dropped = multisetMinus(b ?? const <String>[], a ?? const <String>[]);
    final List<String> added = multisetMinus(a ?? const <String>[], b ?? const <String>[]);
    if (dropped.isEmpty && added.isEmpty && inBefore == inAfter) {
      continue;
    }
    final List<String> droppedNoWs = dropped
        .map(_stripWs)
        .where((String l) => l.length > 1)
        .toList();
    final List<String> addedNoWs = added.map(_stripWs).where((String l) => l.length > 1).toList();
    if (!(inBefore && inAfter) ||
        multisetMinus(droppedNoWs, addedNoWs).isNotEmpty ||
        multisetMinus(addedNoWs, droppedNoWs).isNotEmpty) {
      whitespaceOnly = false;
    }
    if (!(inBefore && inAfter) || !<String>[...dropped, ...added].every(_isCommentOrBlank)) {
      commentOnly = false;
    }
    files.add(<String, Object?>{
      'file': name,
      'change': !inBefore
          ? 'file newly added to the PR'
          : !inAfter
          ? 'file no longer part of the PR'
          : 'modified',
      'test': _isTestPath(name),
      'droppedLines': dropped,
      'newLines': added,
    });
  }
  final int changedLines = files.fold<int>(
    0,
    (int sum, Map<String, Object?> f) =>
        sum + (f['droppedLines']! as List<String>).length + (f['newLines']! as List<String>).length,
  );
  String classification;
  if (files.isEmpty && unknownFiles.isEmpty) {
    classification = 'identical';
  } else if (unknownFiles.isEmpty && whitespaceOnly) {
    classification = 'whitespace_only';
  } else {
    classification = 'changed';
  }
  return <String, Object?>{
    'classification': classification,
    'changedFiles': files.length,
    'changedLines': changedLines,
    'onlyTestFiles': files.isNotEmpty && files.every((Map<String, Object?> f) => f['test'] == true),
    'onlyCommentOrBlankLines': files.isNotEmpty && commentOnly,
    'filesWithoutPatch': unknownFiles,
    'files': files,
  };
}

String renderInterdiff(Map<String, Object?> interdiff, {int? maxLines}) {
  final out = StringBuffer();
  var lines = 0;
  for (final Object? f in list(interdiff, 'files')) {
    out.writeln('  --- ${str(f, 'file')} (${str(f, 'change')})');
    for (final Object? l in list(f, 'droppedLines')) {
      out.writeln('    no longer in PR: $l');
      lines++;
    }
    for (final Object? l in list(f, 'newLines')) {
      out.writeln('    new in PR:       $l');
      lines++;
    }
    if (maxLines != null && lines >= maxLines) {
      out.writeln('    ... (truncated; run `show --pr <N> --interdiff` for everything)');
      break;
    }
  }
  for (final Object? f in list(interdiff, 'filesWithoutPatch')) {
    out.writeln('  --- $f (patch unavailable from GitHub; inspect manually)');
  }
  return out.toString();
}

// ---------------------------------------------------------------------------
// CI analysis
// ---------------------------------------------------------------------------

const Set<String> kLuciFailure = <String>{'Failed', 'Infra Failure', 'Cancelled'};
const Set<String> kLuciSuccess = <String>{'Succeeded', 'Skipped', 'Neutral'};

Future<List<Map<String, Object?>>> buildFailureDetails(String buildId, {int depth = 0}) async {
  final Object? build = await httpJson(
    Uri.parse('$kBuildbucket/prpc/buildbucket.v2.Builds/GetBuild'),
    method: 'POST',
    jsonBody: <String, Object?>{
      'id': buildId,
      'mask': <String, Object?>{'fields': 'id,builder,status,summaryMarkdown,steps'},
    },
  );
  if (build == null) {
    return <Map<String, Object?>>[];
  }
  final steps = <Map<String, Object?>>[];
  for (final Object? step in list(build, 'steps')) {
    final String status = str(step, 'status') ?? '';
    if (status != 'FAILURE' && status != 'INFRA_FAILURE') {
      continue;
    }
    final Object? stdoutLog = list(
      step,
      'logs',
    ).firstWhere((Object? l) => str(l, 'name') == 'stdout', orElse: () => null);
    steps.add(<String, Object?>{
      'step': str(step, 'name'),
      'status': status,
      if (str(step, 'summaryMarkdown') != null)
        'summary': truncate(str(step, 'summaryMarkdown')!, 400),
      if (stdoutLog != null) 'log': '${str(stdoutLog, 'viewUrl')}?format=raw',
    });
  }
  final result = <Map<String, Object?>>[
    <String, Object?>{
      'build': '$kBuildbucket/build/$buildId',
      'builder': str(build, 'builder.builder'),
      'status': str(build, 'status'),
      'summary': truncate(str(build, 'summaryMarkdown') ?? '', 600),
      // Parent steps of a failing leaf step also fail; keep the most specific ones.
      'failingSteps': steps.reversed.take(6).toList().reversed.toList(),
    },
  ];
  if (depth == 0) {
    final Iterable<String> children = RegExp(r'cr-buildbucket\.appspot\.com/build/(\d+)')
        .allMatches(str(build, 'summaryMarkdown') ?? '')
        .map((RegExpMatch m) => m.group(1)!)
        .where((String id) => id != buildId)
        .toSet()
        .take(3);
    for (final child in children) {
      result.addAll(await buildFailureDetails(child, depth: 1));
    }
  }
  return result;
}

Future<Map<String, Object?>> analyzeCi(Map<String, Object?> pr, {required bool deep}) async {
  final String head = str(pr, 'headRefOid')!;
  final List<Object?> contexts = list(pr, 'head.nodes.0.commit.statusCheckRollup.contexts.nodes');
  final failures = <Map<String, Object?>>[];
  final pending = <String>[];
  final info = <String>[];
  final dashboardUrl = '$kDashboard/#/presubmit?repo=$kRepo&sha=$head';

  for (final c in contexts) {
    if (str(c, '__typename') == 'StatusContext') {
      final String name = str(c, 'context') ?? '';
      final String state = str(c, 'state') ?? '';
      if (name == 'tree-status') {
        if (state != 'SUCCESS') {
          info.add(
            'tree-status is $state (the $kBaseBranch tree is not green; not caused by this PR)',
          );
        }
        continue;
      }
      if (state == 'FAILURE' || state == 'ERROR') {
        failures.add(<String, Object?>{
          'source': 'status',
          'name': name,
          'status': state,
          'summary': str(c, 'description'),
          'url': str(c, 'targetUrl'),
        });
      } else if (state == 'PENDING' || state == 'EXPECTED') {
        pending.add('$name (${str(c, 'description') ?? state})');
      }
      continue;
    }
    final String name = str(c, 'name') ?? '';
    final String app = str(c, 'checkSuite.app.slug') ?? '';
    final String status = str(c, 'status') ?? '';
    final String conclusion = str(c, 'conclusion') ?? '';
    // The LUCI jobs are summarised by the dashboard below.
    if (app == 'flutter-dashboard' && <String>{'Presubmit', 'Dashboard Checks'}.contains(name)) {
      continue;
    }
    if (status != 'COMPLETED') {
      pending.add(name);
      continue;
    }
    if (app == 'github-actions' && conclusion == 'ACTION_REQUIRED') {
      // Handled by the workflow-run query below.
      continue;
    }
    if (<String>{
      'FAILURE',
      'TIMED_OUT',
      'STARTUP_FAILURE',
      'ACTION_REQUIRED',
    }.contains(conclusion)) {
      failures.add(<String, Object?>{
        'source': app == 'github-actions' ? 'github-actions' : 'check',
        'app': app,
        'name': name,
        'status': conclusion,
        'url': str(c, 'detailsUrl'),
        if (app == 'github-actions') 'runId': at(c, 'checkSuite.workflowRun.databaseId'),
        if (app == 'github-actions') 'jobId': at(c, 'databaseId'),
      });
    }
  }

  // LUCI presubmit jobs, via the public flutter-dashboard API.
  final Object? guard = await httpJson(
    Uri.parse('$kDashboard/api/public/get-presubmit-guard?repo=$kRepo&sha=$head'),
  );
  var luciStatus = 'not started';
  var luciJobs = 0;
  if (guard is Map<String, Object?> && guard['stages'] != null) {
    luciStatus = str(guard, 'guard_status') ?? 'unknown';
    final jobs = <String, String>{};
    for (final Object? stage in list(guard, 'stages')) {
      final Object? stageJobs = at(stage, 'jobs');
      if (stageJobs is Map<String, Object?>) {
        stageJobs.forEach((String k, Object? v) => jobs[k] = v.toString());
      }
    }
    luciJobs = jobs.length;
    final failedJobs = <String>[
      for (final MapEntry<String, String> e in jobs.entries)
        if (kLuciFailure.contains(e.value)) e.key,
    ];
    pending.addAll(<String>[
      for (final MapEntry<String, String> e in jobs.entries)
        if (!kLuciFailure.contains(e.value) && !kLuciSuccess.contains(e.value))
          'LUCI ${e.key} (${e.value})',
    ]);
    final Object? guardCheckRunId = guard['check_run_id'];
    for (final job in failedJobs) {
      final failure = <String, Object?>{
        'source': 'luci',
        'name': job,
        'status': jobs[job],
        'url': dashboardUrl,
        'infraFailure': jobs[job] == 'Infra Failure',
      };
      if (deep) {
        final Object? attempts = await httpJson(
          Uri.parse(
            '$kDashboard/api/public/get-presubmit-job'
            '?repo=$kRepo&check_run_id=$guardCheckRunId&job_name=${Uri.encodeQueryComponent(job)}',
          ),
        );
        if (attempts is List<Object?> && attempts.isNotEmpty) {
          final Object? latest = attempts.reduce(
            (Object? a, Object? b) =>
                ((at(a, 'attempt_number') as int?) ?? 0) >= ((at(b, 'attempt_number') as int?) ?? 0)
                ? a
                : b,
          );
          failure['attempt'] = at(latest, 'attempt_number');
          failure['summary'] = truncate(str(latest, 'summary') ?? '', 600);
          if (at(latest, 'log_analysis') != null) {
            failure['logAnalysis'] = truncate(jsonEncode(at(latest, 'log_analysis')), 1500);
          }
          final String? buildId = str(latest, 'build_id');
          if (buildId != null) {
            failure['builds'] = await buildFailureDetails(buildId);
          }
        }
      }
      failures.add(failure);
    }
  } else if (labelSet(pr).contains(kCicdLabel)) {
    pending.add('LUCI presubmit (not yet scheduled)');
  }

  if (deep) {
    for (final f in failures) {
      if (f['source'] == 'github-actions' && f['runId'] != null) {
        try {
          f['runAttempt'] = await ghJson(<String>[
            'api',
            'repos/$kSlug/actions/runs/${f['runId']}',
            '--jq',
            '.run_attempt',
          ]);
        } on CommandException {
          // Leave unknown.
        }
      }
    }
  }

  final List<Map<String, Object?>> awaitingApproval = await workflowsAwaitingApproval(head);
  if (awaitingApproval.isNotEmpty) {
    pending.add(
      'GitHub Actions awaiting approval: '
      '${awaitingApproval.map((Map<String, Object?> r) => r['name']).join(', ')}',
    );
  }

  final state = failures.isNotEmpty
      ? 'failing'
      : pending.isNotEmpty
      ? 'pending'
      : 'passing';
  return <String, Object?>{
    'state': state,
    'dashboard': dashboardUrl,
    'luciStatus': luciStatus,
    'luciJobs': luciJobs,
    'failures': failures,
    'pending': pending,
    'awaitingApproval': awaitingApproval,
    'info': info,
  };
}

/// GitHub Actions workflow runs on [sha] that will not start until a
/// maintainer approves them (first-time contributors, forks).
Future<List<Map<String, Object?>>> workflowsAwaitingApproval(String sha) async {
  Object? runs;
  try {
    runs = await ghJson(<String>[
      'api',
      'repos/$kSlug/actions/runs?head_sha=$sha&per_page=100',
      '--jq',
      '[.workflow_runs[] | {id, name, path, conclusion, status, created_at, html_url}]',
    ]);
  } on CommandException {
    return <Map<String, Object?>>[];
  }
  if (runs is! List<Object?>) {
    return <Map<String, Object?>>[];
  }
  // Only the most recent run of each workflow matters; an older run that
  // awaited approval may have been superseded by an approved one.
  final latest = <String, Map<String, Object?>>{};
  for (final Object? r in runs) {
    if (r is! Map<String, Object?>) {
      continue;
    }
    final String path = str(r, 'path') ?? str(r, 'name') ?? '';
    final Map<String, Object?>? existing = latest[path];
    if (existing == null ||
        (str(r, 'created_at') ?? '').compareTo(str(existing, 'created_at') ?? '') > 0) {
      latest[path] = r;
    }
  }
  return <Map<String, Object?>>[
    for (final MapEntry<String, Map<String, Object?>> e in latest.entries)
      if (!kIgnoredApprovalWorkflows.contains(e.key) &&
          (e.value['conclusion'] == 'action_required' || e.value['status'] == 'action_required'))
        <String, Object?>{'id': e.value['id'], 'name': e.value['name'], 'url': e.value['html_url']},
  ];
}

// ---------------------------------------------------------------------------
// Per-PR facts and recommendations
// ---------------------------------------------------------------------------

Future<Map<String, Object?>?> collectFacts(int number, String user, {required bool deep}) async {
  final Map<String, Object?> pr = await fetchPr(number);
  final Map<String, Object?> approval = analyzeApproval(pr, user);
  final Set<String> labels = labelSet(pr);
  final Map<String, Object?> approvals = analyzeApprovals(pr);
  final facts = <String, Object?>{
    'number': number,
    'id': pr['id'],
    'title': pr['title'],
    'url': pr['url'],
    'author': str(pr, 'author.login'),
    'authorAssociation': pr['authorAssociation'],
    'state': pr['state'],
    'isDraft': pr['isDraft'],
    'head': pr['headRefOid'],
    'headRepository': str(pr, 'headRepository.nameWithOwner'),
    'maintainerCanModify': pr['maintainerCanModify'],
    'mergeable': pr['mergeable'],
    'mergeStateStatus': pr['mergeStateStatus'],
    'labels': labels.toList()..sort(),
    'hasCicd': labels.contains(kCicdLabel),
    'approval': approval,
    'approvals': approvals,
    'autosubmit': analyzeAutosubmit(pr, approvals),
  };
  if (approval['status'] == 'never') {
    return null;
  }

  // Has the author already been asked to resolve conflicts? Never ask twice.
  DateTime lastPush = date(pr, 'head.nodes.0.commit.committedDate') ?? DateTime(1970);
  for (final Object? e in list(pr, 'timeline')) {
    if (str(e, '__typename') == 'HeadRefForcePushedEvent') {
      final DateTime? t = date(e, 'createdAt');
      if (t != null && t.isAfter(lastPush)) {
        lastPush = t;
      }
    }
  }
  final Object? conflictComment = list(pr, 'timeline').lastWhere(
    (Object? e) =>
        str(e, '__typename') == 'IssueComment' &&
        str(e, 'author.login') == user &&
        kConflictMention.hasMatch(str(e, 'body') ?? ''),
    orElse: () => null,
  );
  if (conflictComment != null) {
    final DateTime askedAt = date(conflictComment, 'createdAt')!;
    facts['conflictComment'] = <String, Object?>{
      'url': str(conflictComment, 'url'),
      'at': askedAt.toIso8601String(),
      'daysAgo': DateTime.now().toUtc().difference(askedAt).inDays,
      'pushedSince': lastPush.isAfter(askedAt),
    };
  }

  if (pr['state'] != 'OPEN' || pr['isDraft'] == true) {
    facts['recommendation'] = recommend(facts);
    return facts;
  }

  final Map<String, Object?>? headCompare = await compareWithBase(str(pr, 'headRefOid')!);
  final DateTime? mergeBaseDate = date(headCompare, 'merge_base_date');
  final int? baseAgeDays = mergeBaseDate == null
      ? null
      : DateTime.now().toUtc().difference(mergeBaseDate).inDays;
  facts['base'] = <String, Object?>{
    'mergeBase': str(headCompare, 'merge_base'),
    'mergeBaseDate': mergeBaseDate?.toIso8601String(),
    'ageDays': baseAgeDays,
    'behindBy': at(headCompare, 'behind_by'),
    'stale': baseAgeDays != null && baseAgeDays > kStaleBaseDays,
  };

  if (approval['status'] == 'dismissed') {
    final String? approvedCommit = str(approval, 'reviewedCommit');
    final Map<String, Object?>? approvedCompare = approvedCommit == null
        ? null
        : await compareWithBase(approvedCommit);
    approval['interdiff'] = computeInterdiff(approvedCompare, headCompare);
  }

  facts['ci'] = await analyzeCi(pr, deep: deep);
  facts['recommendation'] = recommend(facts);
  return facts;
}

/// Encodes the deterministic parts of the shepherding policy. Anything
/// that requires judgment is returned in `judgments` for the agent.
Map<String, Object?> recommend(Map<String, Object?> f) {
  final steps = <String>[];
  final judgments = <String>[];
  final notes = <String>[];
  final n = f['number']! as int;
  final String approvalStatus = str(f, 'approval.status')!;
  final String autosubmitPolicy = str(f, 'autosubmit.policy')!;

  if (f['isDraft'] == true) {
    notes.add('Skipped: PR is a draft.');
    return _rec(steps, judgments, notes);
  }
  if (approvalStatus == 'changes_requested') {
    notes.add('Skipped: your latest review requests changes.');
    return _rec(steps, judgments, notes);
  }
  if (f['mergeable'] == 'CONFLICTING') {
    if (f['conflictComment'] != null) {
      steps.add('flag --pr $n --kind conflicts --reason "${conflictFlagReason(f)}"');
    } else {
      steps.add('comment-conflicts --pr $n');
    }
    if (approvalStatus == 'dismissed') {
      notes.add('Your approval was dismissed; re-evaluate after conflicts are resolved.');
    }
    return _rec(steps, judgments, notes);
  }

  final List<Object?> awaitingApproval = list(f, 'ci.awaitingApproval');
  if (awaitingApproval.isNotEmpty) {
    steps.add(
      'flag --pr $n --kind workflow-approval --reason "Approve ${awaitingApproval.length} '
      'GitHub Actions workflow run(s) waiting to run '
      '(${awaitingApproval.map((Object? r) => str(r, 'name')).join(', ')}): ${f['url']}"',
    );
  }

  var approvalResolved = approvalStatus == 'active';
  if (approvalStatus == 'dismissed') {
    final String classification = str(f, 'approval.interdiff.classification') ?? 'unavailable';
    if (at(f, 'approval.dismissal.manual') == true) {
      steps.add(
        'flag --pr $n --kind review --reason "Your approval was dismissed manually by '
        '@${str(f, 'approval.dismissal.by')}: ${str(f, 'approval.dismissal.message')}"',
      );
    } else if (classification == 'identical' || classification == 'whitespace_only') {
      steps.add(
        'reapprove --pr $n --reason "${classification == 'identical' ? 'Rebase/merge only: PR diff unchanged since approval' : 'Whitespace/formatting-only changes since approval'}"',
      );
      approvalResolved = true;
    } else if (classification == 'unavailable') {
      judgments.add(
        'DISMISSAL: ${str(f, 'approval.interdiff.explanation')} '
        'Inspect `gh pr diff $n` and the commits since approval. If unsure, flag (kind review).',
      );
    } else {
      judgments.add(
        'DISMISSAL: decide if the interdiff (${at(f, 'approval.interdiff.changedLines')} '
        'line(s) in ${at(f, 'approval.interdiff.changedFiles')} file(s)) is substantive. '
        'Unsubstantive -> reapprove; substantive -> flag --kind review.',
      );
    }
  }

  final String ciState = str(f, 'ci.state') ?? 'unknown';
  final prefix = approvalResolved ? '' : 'IF you re-approve: ';
  if (approvalResolved || judgments.isNotEmpty) {
    if (f['hasCicd'] != true) {
      if (approvalStatus == 'active') {
        steps.add(
          '${prefix}add-label --pr $n --label $kCicdLabel --reason "CICD label was missing"',
        );
      }
      notes.add(
        'CICD label is missing, so CI has not run on the current head; evaluate CI on the next run.',
      );
    } else if (ciState == 'pending') {
      notes.add('CI in progress (${list(f, 'ci.pending').length} pending).');
    } else if (ciState == 'passing' && approvalStatus == 'active') {
      if (autosubmitPolicy == 'readd') {
        steps.add(
          'add-label --pr $n --label $kAutosubmitLabel --reason "CI green; ${str(f, 'autosubmit.why')}"',
        );
      } else if (autosubmitPolicy == 'never') {
        steps.add(
          'flag --pr $n --kind autosubmit --reason "Approved and CI green; autosubmit was never '
          'applied, so add it yourself if it is ready to land."',
        );
      } else if (autosubmitPolicy != 'present') {
        steps.add(
          'flag --pr $n --kind autosubmit --reason "Approved and CI green; '
          'autosubmit not re-added: ${str(f, 'autosubmit.why')}."',
        );
      }
    } else if (ciState == 'failing') {
      final List<Object?> failures = list(f, 'ci.failures');
      final bool allInfra = failures.every((Object? x) => at(x, 'infraFailure') == true);
      judgments.add(
        '${prefix}CI: ${failures.length} failing check(s)'
        '${allInfra ? ' (all LUCI Infra Failures -> not caused by the PR)' : ''}. '
        'Attribute each failure to the PR or to something else. '
        'Base is ${at(f, 'base.ageDays')} day(s) old${at(f, 'base.stale') == true ? ' (STALE)' : ''}.',
      );
    }
  }
  return _rec(steps, judgments, notes);
}

Map<String, Object?> _rec(List<String> steps, List<String> judgments, List<String> notes) =>
    <String, Object?>{'steps': steps, 'judgments': judgments, 'notes': notes};

String conflictFlagReason(Map<String, Object?> f) {
  final Object? c = f['conflictComment'];
  final Object? days = at(c, 'daysAgo');
  return 'Still has merge conflicts; you already asked '
      '${days == 0 ? 'today' : '$days day(s) ago'}'
      '${at(c, 'pushedSince') == true ? ' (the author has pushed since, but conflicts remain)' : ' and the author has not pushed since'}'
      ': ${str(c, 'url')}';
}

String statusLine(Map<String, Object?> f) {
  final parts = <String>[
    'approval ${str(f, 'approval.status')}',
    if (f['mergeable'] == 'CONFLICTING') 'CONFLICTING',
    'CI ${str(f, 'ci.state') ?? 'n/a'}',
    if (f['hasCicd'] != true) 'no CICD',
    'autosubmit ${str(f, 'autosubmit.policy')}',
  ];
  return parts.join(', ');
}

String truncate(String s, int max) => s.length <= max ? s : '${s.substring(0, max)}…';

void printFacts(Map<String, Object?> f, {int interdiffLines = 60}) {
  final out = StringBuffer();
  out.writeln('=' * 78);
  out.writeln('#${f['number']} ${f['title']}');
  out.writeln('${f['url']}  by @${f['author']} (${f['authorAssociation']})');
  out.writeln('Status: ${statusLine(f)}');
  out.writeln('Labels: ${(f['labels']! as List<Object?>).join(', ')}');
  final approvals = f['approvals']! as Map<String, Object?>;
  out.writeln(
    'Approvers: ${(approvals['approvers']! as List<Object?>).join(', ')} '
    '(team approvals: ${approvals['memberApprovals']}${approvals['needsTwo'] == true ? ', needs 2 (third-party author)' : ''})'
    '${(approvals['changesRequestedBy']! as List<Object?>).isNotEmpty ? '; changes requested by ${(approvals['changesRequestedBy']! as List<Object?>).join(', ')}' : ''}',
  );
  out.writeln('Autosubmit: ${str(f, 'autosubmit.policy')} — ${str(f, 'autosubmit.why')}');
  if (at(f, 'autosubmit.lastBotComment') != null) {
    out.writeln(
      '  last auto-submit bot comment (${str(f, 'autosubmit.lastBotComment.at')}): '
      '${str(f, 'autosubmit.lastBotComment.body')?.replaceAll('\n', ' ')}',
    );
  }
  if (f['base'] != null) {
    out.writeln(
      'Base: merge-base ${str(f, 'base.mergeBaseDate')} (${at(f, 'base.ageDays')} days old, '
      '${at(f, 'base.behindBy')} commits behind $kBaseBranch)${at(f, 'base.stale') == true ? ' STALE' : ''}',
    );
  }
  if (f['conflictComment'] != null) {
    out.writeln(
      'Conflict comment: you asked at ${str(f, 'conflictComment.at')} '
      '(${at(f, 'conflictComment.pushedSince') == true ? 'pushed since' : 'no push since'}) '
      '${str(f, 'conflictComment.url')}',
    );
  }
  if (str(f, 'approval.status') == 'dismissed') {
    out.writeln(
      'Dismissal: by @${str(f, 'approval.dismissal.by')} at ${str(f, 'approval.dismissal.at')}'
      '${at(f, 'approval.dismissal.manual') == true ? ' MANUAL: "${str(f, 'approval.dismissal.message')}"' : ' (new commits pushed)'}',
    );
    out.writeln(
      '  approved commit ${str(f, 'approval.reviewedCommit')?.substring(0, 10)} -> head ${str(f, 'head')?.substring(0, 10)}',
    );
    for (final Object? c in list(f, 'approval.commitsSinceApproval')) {
      out.writeln(
        '  commit ${str(c, 'oid')} by ${str(c, 'author')}${at(c, 'merge') == true ? ' (merge)' : ''}: ${str(c, 'headline')}',
      );
    }
    for (final Object? p in list(f, 'approval.forcePushesSinceApproval')) {
      out.writeln('  force-push by @${str(p, 'by')} at ${str(p, 'at')}');
    }
    final Object? interdiff = at(f, 'approval.interdiff');
    out.writeln(
      '  interdiff: ${str(interdiff, 'classification')}'
      '${str(interdiff, 'classification') == 'changed' ? ' (${at(interdiff, 'changedLines')} lines, ${at(interdiff, 'changedFiles')} files'
                '${at(interdiff, 'onlyTestFiles') == true ? ', test files only' : ''}'
                '${at(interdiff, 'onlyCommentOrBlankLines') == true ? ', comment/blank lines only' : ''})' : ''}'
      '${str(interdiff, 'explanation') != null ? ' — ${str(interdiff, 'explanation')}' : ''}',
    );
    if (str(interdiff, 'classification') == 'changed') {
      out.write(renderInterdiff(interdiff! as Map<String, Object?>, maxLines: interdiffLines));
    }
  }
  final Object? ci = f['ci'];
  if (ci != null) {
    out.writeln(
      'CI: ${str(ci, 'state')} (LUCI: ${str(ci, 'luciStatus')}, ${at(ci, 'luciJobs')} jobs) ${str(ci, 'dashboard')}',
    );
    for (final Object? i in list(ci, 'info')) {
      out.writeln('  info: $i');
    }
    for (final Object? r in list(ci, 'awaitingApproval')) {
      out.writeln('  AWAITING APPROVAL [github-actions] ${str(r, 'name')}  ${str(r, 'url')}');
    }
    for (final Object? x in list(ci, 'failures')) {
      out.writeln(
        '  FAIL [${str(x, 'source')}] ${str(x, 'name')}: ${str(x, 'status')}'
        '${at(x, 'attempt') != null ? ' (attempt ${at(x, 'attempt')})' : ''}'
        '${at(x, 'runAttempt') != null ? ' (run attempt ${at(x, 'runAttempt')})' : ''}'
        '${at(x, 'runId') != null ? ' runId=${at(x, 'runId')}' : ''}  ${str(x, 'url')}',
      );
      if (str(x, 'summary')?.isNotEmpty ?? false) {
        out.writeln('    summary: ${str(x, 'summary')!.replaceAll('\n', ' ')}');
      }
      if (str(x, 'logAnalysis') != null) {
        out.writeln('    dashboard log analysis: ${str(x, 'logAnalysis')}');
      }
      for (final Object? b in list(x, 'builds')) {
        out.writeln('    build ${str(b, 'builder')} ${str(b, 'status')} ${str(b, 'build')}');
        for (final Object? s in list(b, 'failingSteps')) {
          out.writeln(
            '      step "${str(s, 'step')}" ${str(s, 'status')}${str(s, 'log') != null ? ' log: ${str(s, 'log')}' : ''}',
          );
        }
      }
    }
  }
  final Object? rec = f['recommendation'];
  if (rec != null) {
    for (final Object? s in list(rec, 'steps')) {
      out.writeln('RECOMMENDED: $s');
    }
    for (final Object? j in list(rec, 'judgments')) {
      out.writeln('JUDGMENT NEEDED: $j');
    }
    for (final Object? note in list(rec, 'notes')) {
      out.writeln('NOTE: $note');
    }
  }
  stdout.write(out);
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

Future<void> cmdStart(Args args) async {
  final String user =
      args.option('user') ?? (await gh(<String>['api', 'user', '--jq', '.login'])).trim();
  final now = DateTime.now();
  final String id = now.toIso8601String().replaceAll(':', '').replaceAll('.', '-');
  final dir = Directory('${stateDir().path}/runs/$id')..createSync(recursive: true);
  final meta = <String, Object?>{
    'id': id,
    'startedAt': now.toIso8601String(),
    'user': user,
    'dryRun': args.flag('dry-run'),
  };
  File('${dir.path}/meta.json').writeAsStringSync(jsonEncode(meta));
  File('${stateDir().path}/latest').writeAsStringSync(dir.path);
  stdout.writeln('Started run $id for @$user${meta['dryRun'] == true ? ' (DRY RUN)' : ''}.');
  stdout.writeln('Run directory: ${dir.path}');
}

Future<void> cmdCollect(Args args) async {
  final Run run = await Run.current();
  List<int> numbers = args
      .multi('pr')
      .map((String s) => int.parse(s.replaceFirst('#', '')))
      .toList();
  if (numbers.isEmpty) {
    stdout.writeln('Searching for open $kSlug PRs reviewed by @${run.user}...');
    numbers = await searchApprovedPrNumbers(run.user);
  }
  stdout.writeln('Inspecting ${numbers.length} PR(s)...');
  final List<Map<String, Object?>?> results = await pool<Map<String, Object?>?>(
    <Future<Map<String, Object?>?> Function()>[
      for (final int n in numbers)
        () async {
          try {
            return await collectFacts(n, run.user, deep: true);
          } on Object catch (e) {
            stderr.writeln('Failed to collect #$n: $e');
            return <String, Object?>{'number': n, 'error': e.toString()};
          }
        },
    ],
  );
  var count = 0;
  for (final facts in results) {
    if (facts == null) {
      continue;
    }
    run.upsertSnapshot(facts);
    count++;
    if (facts['error'] != null) {
      stdout.writeln('=' * 78);
      stdout.writeln('#${facts['number']}: ERROR collecting facts: ${facts['error']}');
      continue;
    }
    printFacts(facts);
  }
  stdout.writeln('=' * 78);
  stdout.writeln(
    '$count PR(s) you have approved (of ${numbers.length} reviewed). '
    'Snapshot: ${run.snapshotFile.path}',
  );
}

Future<void> cmdShow(Args args) async {
  final Run run = await Run.current();
  final int n = args.requireInt('pr');
  final Map<String, Object?>? facts = run.snapshotFor(n);
  if (facts == null) {
    throw UsageException('#$n is not in the snapshot; run `collect --pr $n` first.');
  }
  if (args.flag('interdiff')) {
    final Object? interdiff = at(facts, 'approval.interdiff');
    stdout.write(
      interdiff == null
          ? 'No interdiff (approval not dismissed).\n'
          : renderInterdiff(interdiff as Map<String, Object?>),
    );
  } else if (args.flag('json')) {
    stdout.writeln(const JsonEncoder.withIndent('  ').convert(facts));
  } else {
    printFacts(facts, interdiffLines: 100000);
  }
}

Future<void> cmdLog(Args args) async {
  String url = args.require('url');
  if (url.contains('logs.chromium.org') && !url.contains('format=raw')) {
    url = '$url${url.contains('?') ? '&' : '?'}format=raw';
  }
  final String? text = await httpText(Uri.parse(url));
  if (text == null) {
    throw UsageException('Could not fetch $url');
  }
  final List<String> lines = const LineSplitter().convert(text);
  final String? pattern = args.option('grep');
  if (pattern != null) {
    final re = RegExp(pattern, caseSensitive: false);
    final int context = int.tryParse(args.option('context') ?? '') ?? 3;
    final shown = <int>{};
    for (var i = 0; i < lines.length; i++) {
      if (re.hasMatch(lines[i])) {
        for (
          int j = (i - context).clamp(0, lines.length);
          j <= (i + context).clamp(0, lines.length - 1);
          j++
        ) {
          if (shown.add(j)) {
            stdout.writeln('${j + 1}: ${lines[j]}');
          }
        }
        stdout.writeln('--');
        if (shown.length > 400) {
          stdout.writeln('(stopping after 400 lines)');
          break;
        }
      }
    }
    return;
  }
  final int count = int.tryParse(args.option('lines') ?? '') ?? 150;
  stdout.writeln(lines.skip(lines.length > count ? lines.length - count : 0).join('\n'));
}

Future<Map<String, Object?>> freshFacts(Run run, int n) async {
  final Map<String, Object?>? facts = await collectFacts(n, run.user, deep: false);
  if (facts == null) {
    throw UsageException('#$n has never been approved by @${run.user}.');
  }
  run.upsertSnapshot(<String, Object?>{...?run.snapshotFor(n), ...facts});
  return facts;
}

Future<void> mutate(Run run, List<String> ghArgs) async {
  if (run.dryRun) {
    return;
  }
  await gh(ghArgs);
}

Future<void> addLabel(Run run, int n, String label, String reason) async {
  await mutate(run, <String>[
    'api',
    '-X',
    'POST',
    'repos/$kSlug/issues/$n/labels',
    '-f',
    'labels[]=$label',
    '--silent',
  ]);
  run.action(n, 'Added label `$label`', reason);
}

/// Applies the approval + label policy shared by `reapprove` and `rebase`.
Future<void> reattach(Run run, Map<String, Object?> facts, String reason) async {
  final n = facts['number']! as int;
  if (str(facts, 'approval.status') != 'active') {
    await mutate(run, <String>['pr', 'review', '$n', '-R', kSlug, '--approve']);
    run.action(n, 'Re-approved', reason, url: facts['url'] as String?);
  }
  if (facts['hasCicd'] != true) {
    await addLabel(run, n, kCicdLabel, 'Re-attached after: $reason');
  }
  switch (str(facts, 'autosubmit.policy')) {
    case 'present':
      break;
    case 'readd':
      await addLabel(
        run,
        n,
        kAutosubmitLabel,
        'Re-attached because ${str(facts, 'autosubmit.why')}',
      );
    case 'never':
    default:
      run.flag(n, 'autosubmit', autosubmitFlagReason(facts));
  }
}

String autosubmitFlagReason(Map<String, Object?> facts) =>
    str(facts, 'autosubmit.policy') == 'never'
    ? 'Approved, but autosubmit was never applied; add it yourself if it is ready to land.'
    : 'autosubmit not re-added: ${str(facts, 'autosubmit.why')}.';

Future<void> cmdReapprove(Args args) async {
  final Run run = await Run.current();
  final int n = args.requireInt('pr');
  final String reason = args.require('reason');
  final Map<String, Object?> facts = await freshFacts(run, n);
  if (facts['mergeable'] == 'CONFLICTING') {
    throw UsageException('#$n has merge conflicts; use comment-conflicts instead.');
  }
  if (at(facts, 'approval.dismissal.manual') == true) {
    throw UsageException('#$n approval was dismissed manually; flag it instead of re-approving.');
  }
  await reattach(run, facts, reason);
}

Future<void> cmdRebase(Args args) async {
  final Run run = await Run.current();
  final int n = args.requireInt('pr');
  final String reason = args.require('reason');
  final Map<String, Object?> before = await freshFacts(run, n);
  if (before['mergeable'] != 'MERGEABLE') {
    run.flag(
      n,
      'ci',
      'Wanted to rebase onto $kBaseBranch ($reason) but mergeable=${before['mergeable']}.',
    );
    return;
  }
  if (before['maintainerCanModify'] != true && before['headRepository'] != kSlug) {
    run.flag(
      n,
      'ci',
      'Wanted to rebase onto $kBaseBranch ($reason) but maintainers cannot push to the fork.',
    );
    return;
  }
  final oldHead = before['head']! as String;
  if (run.dryRun) {
    run.action(n, 'Rebased onto `$kBaseBranch`', reason);
    await reattach(run, <String, Object?>{
      ...before,
      'approval': <String, Object?>{'status': 'dismissed'},
      'hasCicd': false,
    }, 'rebase onto $kBaseBranch');
    return;
  }
  try {
    await graphql(
      r'mutation($id: ID!, $head: GitObjectID!) { updatePullRequestBranch(input: {pullRequestId: $id, expectedHeadOid: $head, updateMethod: REBASE}) { pullRequest { headRefOid } } }',
      <String, Object?>{'id': before['id'], 'head': oldHead},
    );
  } on CommandException catch (e) {
    run.flag(
      n,
      'ci',
      'Rebase onto $kBaseBranch failed: ${truncate(e.stdout.trim().isEmpty ? e.stderr : e.stdout, 300)}',
    );
    return;
  }
  // Wait for the new head, and for flutter-dashboard to strip CICD after the push,
  // so that the label we add afterwards is not removed.
  var after = before;
  for (var i = 0; i < 20; i++) {
    await sleep(3);
    after = await freshFacts(run, n);
    if (after['head'] != oldHead) {
      break;
    }
  }
  if (after['head'] == oldHead) {
    run.flag(
      n,
      'ci',
      'Requested a rebase onto $kBaseBranch, but the head did not change within 60s.',
    );
    return;
  }
  run.action(
    n,
    'Rebased onto `$kBaseBranch`',
    '$reason (${oldHead.substring(0, 10)} -> ${(after['head']! as String).substring(0, 10)})',
  );
  if (before['hasCicd'] == true) {
    for (var i = 0; i < 15 && after['hasCicd'] == true; i++) {
      await sleep(3);
      after = await freshFacts(run, n);
    }
  }
  await sleep(5);
  after = await freshFacts(run, n);
  await reattach(run, after, 'rebase onto $kBaseBranch');
}

Future<void> cmdAddLabel(Args args) async {
  final Run run = await Run.current();
  final int n = args.requireInt('pr');
  final String label = args.require('label');
  final String reason = args.require('reason');
  final Map<String, Object?> facts = await freshFacts(run, n);
  if ((facts['labels']! as List<Object?>).contains(label)) {
    stdout.writeln('#$n already has `$label`; nothing to do.');
    return;
  }
  final bool addedThisRun = run
      .readLog('actions')
      .any((Map<String, Object?> a) => a['pr'] == n && a['action'] == 'Added label `$label`');
  if (addedThisRun) {
    stdout.writeln('`$label` was already added to #$n during this run; nothing to do.');
    return;
  }
  if (label == kAutosubmitLabel &&
      str(facts, 'autosubmit.policy') != 'readd' &&
      !args.flag('force')) {
    run.flag(n, 'autosubmit', autosubmitFlagReason(facts));
    return;
  }
  await addLabel(run, n, label, reason);
}

Future<void> cmdRerun(Args args) async {
  final Run run = await Run.current();
  final int n = args.requireInt('pr');
  final String runId = args.require('run-id');
  final String reason = args.require('reason');
  final Object? attempt = await ghJson(<String>[
    'api',
    'repos/$kSlug/actions/runs/$runId',
    '--jq',
    '.run_attempt',
  ]);
  if (attempt is int && attempt >= 2) {
    run.flag(
      n,
      'ci',
      'GitHub Actions run $runId already failed after $attempt attempts: '
          'https://github.com/$kSlug/actions/runs/$runId',
    );
    return;
  }
  await mutate(run, <String>['run', 'rerun', runId, '--failed', '-R', kSlug]);
  run.action(
    n,
    'Re-ran failed GitHub Actions jobs',
    reason,
    url: 'https://github.com/$kSlug/actions/runs/$runId',
  );
}

Future<void> cmdCommentConflicts(Args args) async {
  final Run run = await Run.current();
  final int n = args.requireInt('pr');
  final Map<String, Object?> facts = await freshFacts(run, n);
  if (facts['mergeable'] != 'CONFLICTING') {
    stdout.writeln('#$n is ${facts['mergeable']}; no comment needed.');
    return;
  }
  if (facts['conflictComment'] != null) {
    stdout.writeln(
      '#$n: already asked (${str(facts, 'conflictComment.url')}); not commenting again.',
    );
    run.flag(n, 'conflicts', conflictFlagReason(facts));
    return;
  }
  String? url;
  if (!run.dryRun) {
    url = (await gh(<String>['pr', 'comment', '$n', '-R', kSlug, '--body', kConflictComment]))
        .trim();
  }
  run.action(n, 'Commented', '"$kConflictComment"', url: url);
}

Future<void> cmdFlag(Args args) async {
  final Run run = await Run.current();
  const kinds = <String>{
    'review',
    'ci',
    'autosubmit',
    'manual-rerun',
    'workflow-approval',
    'conflicts',
    'other',
  };
  final String kind = args.option('kind') ?? 'other';
  if (!kinds.contains(kind)) {
    throw UsageException('--kind must be one of ${kinds.join(', ')}');
  }
  run.flag(args.requireInt('pr'), kind, args.require('reason'));
}

Future<void> cmdNote(Args args) async {
  final Run run = await Run.current();
  run.note(args.requireInt('pr'), args.require('text'));
}

Future<void> cmdReport(Args args) async {
  final Run run = await Run.current();
  final Map<String, Object?> snapshot = run.loadSnapshot();
  final prs = <int, Object?>{
    for (final Object? p in list(snapshot, 'prs')) at(p, 'number')! as int: p,
  };
  String link(int n) {
    final Object? p = prs[n];
    final String url = str(p, 'url') ?? 'https://github.com/$kSlug/pull/$n';
    return '[#$n]($url)';
  }

  String title(int n) {
    final Object? p = prs[n];
    return p == null ? '' : ' ${str(p, 'title')} (@${str(p, 'author')})';
  }

  const kindLabels = <String, String>{
    'review': 'Re-review',
    'ci': 'CI',
    'autosubmit': 'autosubmit',
    'manual-rerun': 'Manual re-run',
    'workflow-approval': 'Approve workflows',
    'conflicts': 'Merge conflicts',
    'other': 'Other',
  };
  final List<Map<String, Object?>> flags = run.readLog('flags');
  final List<Map<String, Object?>> actions = run.readLog('actions');
  final List<Map<String, Object?>> notes = run.readLog('notes');

  final out = StringBuffer();
  out.writeln('# Canonical PR lander report');
  out.writeln();
  out.writeln('Run `${run.meta['id']}` for @${run.user} · ${prs.length} approved PR(s) inspected');
  if (run.dryRun) {
    out.writeln();
    out.writeln(
      '> **DRY RUN** — no changes were made on GitHub; actions below are what *would* have happened.',
    );
  }
  out.writeln();
  out.writeln(
    '## Needs your attention (${flags.map((Map<String, Object?> f) => f['pr']).toSet().length})',
  );
  out.writeln();
  if (flags.isEmpty) {
    out.writeln('_Nothing — all approved PRs are on track._');
  } else {
    final byPr = <int, List<Map<String, Object?>>>{};
    for (final f in flags) {
      byPr.putIfAbsent(f['pr']! as int, () => <Map<String, Object?>>[]).add(f);
    }
    var i = 1;
    for (final MapEntry<int, List<Map<String, Object?>>> e in byPr.entries) {
      out.writeln('${i++}. ${link(e.key)}${title(e.key)}');
      for (final Map<String, Object?> f in e.value) {
        out.writeln('   - **${kindLabels[f['kind']] ?? f['kind']}:** ${f['reason']}');
      }
    }
  }
  out.writeln();
  out.writeln('## Actions taken (${actions.length})');
  out.writeln();
  if (actions.isEmpty) {
    out.writeln('_No actions were taken._');
  } else {
    out.writeln('| Time | PR | Action | Details |');
    out.writeln('| --- | --- | --- | --- |');
    for (final a in actions) {
      final String time = (a['time']! as String).substring(11, 19);
      final url = a['url'] == null ? '' : ' ([link](${a['url']}))';
      final String details = '${a['details']}$url'.replaceAll('|', r'\|').replaceAll('\n', ' ');
      out.writeln(
        '| $time | ${link(a['pr']! as int)} | ${a['dryRun'] == true ? '(dry run) ' : ''}${a['action']} | $details |',
      );
    }
  }
  final mentioned = <int>{
    for (final Map<String, Object?> x in <Map<String, Object?>>[...flags, ...actions])
      x['pr']! as int,
  };
  final List<int> quiet = prs.keys.where((int n) => !mentioned.contains(n)).toList()..sort();
  if (notes.isNotEmpty || quiet.isNotEmpty) {
    out.writeln();
    out.writeln('## Other notes');
    out.writeln();
    for (final note in notes) {
      out.writeln('- ${link(note['pr']! as int)}: ${note['text']}');
    }
    for (final n in quiet) {
      if (notes.any((Map<String, Object?> note) => note['pr'] == n)) {
        continue;
      }
      final Object? p = prs[n];
      if (p is! Map<String, Object?> || p['error'] != null) {
        out.writeln('- ${link(n)}${title(n)}: could not be inspected: ${str(p, 'error')}');
        continue;
      }
      final List<Object?> recNotes = list(p, 'recommendation.notes');
      out.writeln(
        '- ${link(n)}${title(n)}: no action taken — '
        '${recNotes.isEmpty ? statusLine(p) : recNotes.join(' ')}',
      );
    }
  }
  final reportFile = File('${run.dir.path}/report.md')..writeAsStringSync(out.toString());
  stdout.write(out);
  stdout.writeln();
  stdout.writeln('_Saved to ${reportFile.path}_');
}
